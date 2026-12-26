#define SO_HASH_SWAP_ASM
#define LINEAR_TABLE_FIND
#include "so_hash.h"
#include "event_port.h"
#include "io_irq.h"
#include "linear_table.h"
#include "loader_param.h"
#include "console.h"
#include "heap.h"
#include "addr_pair.h"
#include "unit_static.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

typedef linear_table_detail::table lt_table;

#define SEGMENT_GOING           0x997997D2B58E3C01UL
#define SEGMENT_NO_ACCESS       0x997997D2B58E3C02UL
#define SEGMENT_READ_ONLY       0x997997D2B58E3C03UL
#define IOPTE_MISALIGNED        0x4156968E5E0D1602UL
#define IOSEG_NO_SLOT           0x4156968E5E0D1601UL

static inline u64 swap_u64(u64 *p, u64 v)
{
    u64 old;
    __asm__ volatile("1: ldarx %0,0,%2\n\tstdcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old) : "r"(v), "r"(p) : "cr0", "memory");
    return old;
}

static inline u64 arg_status(int arg, int code)
{
    if (arg == 0)
        return (u32)code;
    return (1UL << (arg + 31)) | (u32)code;
}

u64 loader_param_get(loader_param_table *t, const char *name, void *out);
char *ioc_registers(loader_param_table *t);
void configuration_error(const char *msg) __attribute__((noreturn));
unsigned int cpu_count();
int dcache_line_shift();
int thread_count();
bool valid_page_shift(int shift);
extern "C" void set_irq_handler(void *ctl, int irq, void *fn, void *arg);

extern u64 g_pci_share;
extern u64 g_io_fault_message;

extern const u64 k_min_table_size;

extern const u32 g_so_key_bits;

template <class V> struct so_map_entry {
    u64 m_key;
    V *m_value;
};

template <class V> class so_entry : public so_node {
public:
    so_map_entry<V> m_entry;

    ~so_entry()
    {
        if (m_entry.m_value != 0)
            m_entry.m_value->release();
    }
};

template <class V> struct so_counted {
    V *m_ptr;

    so_counted() : m_ptr(0) { }
    so_counted(const so_map_entry<V> &e) : m_ptr(0)
    {
        V *p = e.m_value;
        if (p != 0)
            p->add_ref();
        m_ptr = p;
    }
    ~so_counted()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
    V *get() const { return m_ptr; }
};

static inline so_position so_locate(so_hash *t, u32 h, u32 rkey, bool lookup_only)
{
    return t->find(t->bucket(h, lookup_only), rkey);
}

template <class V> class so_map : public so_hash {
public:
    u64 m_reserved;

    ~so_map() { }
    so_map_entry<V> *find(u64 *key);
    long remove(u64 *key);
    long insert(u64 *key, V **value);
    so_counted<V> get(u64 *key);
};

template <class V> so_map_entry<V> *so_map<V>::find(u64 *key)
{
    u64 h = *key & ~(u64)g_so_key_bits;
    u32 rkey = reverse_bits(h) | 1;
    so_position pos = so_locate(this, h, rkey, true);
    if (pos.link == 0)
        return 0;
    for (;;) {
        so_entry<V> *n = (so_entry<V> *)(pos.cur & ~1UL);
        if (n == 0 || n->so_node::m_key > rkey)
            return 0;
        u64 next = n->m_next;
        int marked = next & 1;
        if (!marked || cas64(pos.link, (u64)n, next & ~1UL) != (u64)n) {
            if (n->so_node::m_key == rkey) {
                u64 ek = n->m_entry.m_key;
                u64 kk = *(volatile u64 *)key;
                if (ek == kk)
                    return &n->m_entry;
            }
            switch (so_iterator_next(&pos)) {
            case 0:
                continue;
            case 2:
                goto restart;
            default:
                return 0;
            }
        }
        n->release();
        pos = so_locate(this, h, rkey, true);
        continue;
    restart:
        pos = so_locate(this, h, rkey, true);
    }
}

#define SO_MAP_STEP                             \
    switch (so_iterator_next(&pos)) {           \
    case 0:                                     \
        continue;                               \
    case 2:                                     \
        goto restart;                           \
    default:                                    \
        return rc;                              \
    }

template <class V> long so_map<V>::remove(u64 *key)
{
    u64 h = *key & ~(u64)g_so_key_bits;
    u32 rkey = reverse_bits(h) | 1;
    long rc = 3;
    so_position pos = so_locate(this, h, rkey, true);
    if (pos.link == 0)
        return 3;
    for (;;) {
        so_entry<V> *n = (so_entry<V> *)(pos.cur & ~1UL);
        if (n == 0 || n->so_node::m_key > rkey)
            return rc;
        u64 next = n->m_next;
        int marked = next & 1;
        if (marked && cas64(pos.link, (u64)n, next & ~1UL) == (u64)n) {
            n->release();
            pos = so_locate(this, h, rkey, true);
            continue;
        }
        if (n->so_node::m_key != rkey)
            SO_MAP_STEP
        u64 ek = n->m_entry.m_key;
        u64 kk = *(volatile u64 *)key;
        if (ek != kk)
            SO_MAP_STEP
        {
            u64 cur = n->m_next;
            u64 succ = cur & ~1UL;
            if (cur != (succ | 1)) {
                if (cas64(&n->m_next, cur, succ | 1) != cur) {
                    pos = so_locate(this, h, rkey, true);
                    continue;
                }
                rc = 0;
            }
            if (cas64(pos.link, (u64)n, succ) == (u64)n) {
                n->release();
                removed();
                return rc;
            }
            pos = so_locate(this, h, rkey, true);
            continue;
        }
    restart:
        pos = so_locate(this, h, rkey, true);
    }
}

template <class V> long so_map<V>::insert(u64 *key, V **value)
{
    u32 h = (u32)*key & ~g_so_key_bits;
    u32 rkey = reverse_bits(h) | 1;
retry:
    so_position pos = so_hash::find(bucket(h, false), rkey);
    if (pos.link == 0)
        goto retry;
    so_entry<V> *n = (so_entry<V> *)(pos.cur & ~1UL);
    for (;;) {
        if (__builtin_expect(n == 0, 0) || __builtin_expect(rkey < n->so_node::m_key, 1)) {
            so_entry<V> *e = new (std::nothrow) so_entry<V>;
            if (e == 0)
                return 1;
            e->m_entry.m_value = 0;
            e->m_next = (u64)n;
            e->so_node::m_key = rkey;
            e->m_entry.m_key = *key;
            V *v = *value;
            if (v != 0)
                v->add_ref();
            e->m_entry.m_value = v;
            if (cas64(pos.link, (u64)n, (u64)e) != (u64)n)
                goto retry;
            e->add_ref();
            added();
            return 0;
        }
        if (rkey == n->so_node::m_key && n->m_entry.m_key == *key)
            return 4;
        switch (so_iterator_next(&pos)) {
        case 0:
        case 1:
            n = (so_entry<V> *)(pos.cur & ~1UL);
            break;
        case 2:
            pos = so_locate(this, h, rkey, false);
            break;
        }
    }
}

template <class V> so_counted<V> so_map<V>::get(u64 *key)
{
    u32 h = (u32)*key & ~g_so_key_bits;
    u32 rkey = reverse_bits(h) | 1;
retry:
    so_position pos = so_hash::find(bucket(h, true), rkey);
    if (pos.link == 0)
        goto retry;
    for (;;) {
        so_entry<V> *n = (so_entry<V> *)(pos.cur & ~1UL);
        if (n == 0 || rkey < n->so_node::m_key)
            return so_counted<V>();
        if (rkey == n->so_node::m_key && n->m_entry.m_key == *key)
            return so_counted<V>(n->m_entry);
        switch (so_iterator_next(&pos)) {
        case 1:
            return so_counted<V>();
        case 2:
            pos = so_locate(this, h, rkey, true);
        }
    }
}

class segment_callback {
public:
    virtual ~segment_callback() { }
    virtual void invoke(void *segment, void *arg) = 0;
};
typedef callback_node<segment_callback> segment_callback_node;

template <class T> class segment_method : public segment_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *segment, void *arg);

    segment_method(T *obj, void (T::*fn)(void *, void *)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *s, void *arg) { (m_obj->*m_fn)(s, arg); }
};

class io_bus;
class io_segment;
class bus_partition;

class memory_segment : public auto_release_object {
public:
    char pad30[0x50 - 0x30];
    u64 m_address;
    u64 m_size;
    char pad60[0x90 - 0x60];
    lf_list m_users;

    virtual bool owned_by(lpar *p) = 0;
    virtual u64 translate(lpar *p, u64 offset, int shift, int write, u64 *real) = 0;
};
class segment_manager {
public:
    memory_segment *find(u64 address, int nowait);
};
static inline segment_manager *segments_of(lpar *p)
{
    u64 a, b;
    ADDR_PAIR(a, b, sym_600f20, sym_600540);
    return (segment_manager *)((u64)p->m_data + a - b);
}

struct partition_lists {
    char pad0[0x80];
    lf_list m_callbacks;
    char pad88[0x90 - 0x88];
    u32 m_ioid_count;
    char pad94[0x98 - 0x94];
    bool m_system;
};
static inline partition_lists *lists(lpar *p) { return (partition_lists *)p; }

class mapped_region : public auto_release_object {
public:
    io_segment *m_segment;
    counted<memory_segment> m_memory;
    segment_callback_node *m_node;
    u64 m_pad48;
    u64 m_first;
    bool m_single;

    mapped_region(u64 *status, io_segment *s, memory_segment *m);
    ~mapped_region();
};

class io_segment : public auto_release_object {
public:
    io_bus *m_bus;
    counted<lpar> m_owner;
    u64 m_number;
    u64 m_size;
    char *m_regs;
    int m_shift;
    so_map<mapped_region> m_regions;
    io_segment *m_next;
    io_segment *m_prev;
    spin_lock m_lock;
    stockpile *m_pool;
    u64 *m_ioptes;
    unsigned short *m_links;
    u32 *m_users;
    bool m_destroyed;
    bool m_ioptes_paged;
    bool m_links_paged;
    bool m_users_paged;
    bool m_fixed;

    io_segment(u64 *status, io_bus *bus, lpar *owner, int shift, u64 size,
               u64 number, u64 last, bool fixed);
    ~io_segment();

    void free_tables();
    mapped_region *find_region(u64 *status, u64 address);
    u64 destroy();
    u64 put(u64 offset, u64 address, u64 ioid, u64 flags);
    u64 put_real(u64 offset, u64 real, u64 ioid, u64 flags)
    {
        if ((real & ((1UL << m_shift) - 1)) != 0)
            return IOPTE_MISALIGNED;
        if (offset >= m_size)
            return 6;
        spin_lock::holder g(&m_lock);
        if (m_destroyed)
            return 7;
        u64 i = offset >> m_shift;
        m_ioptes[i] = flags | (ioid | real);
        flush(&m_ioptes[i]);
        return 0;
    }
    void on_region_event(void *memory, void *arg);

    u64 table_size() const
    {
        u64 n = (8 * (m_size >> m_shift) + 4095) & ~4095UL;
        return n <= k_min_table_size ? k_min_table_size : n;
    }
    void flush(u64 *e)
    {
        __asm__ volatile("sync" ::: "memory");
        *(volatile u64 *)(m_regs + 2312) = ((u64)e & 0x7FFFFFFFFFFFFFFFUL) | 1;
        __asm__ volatile("eieio" ::: "memory");
        while (*(volatile u64 *)(m_regs + 2312) & 1)
            ;
        __asm__ volatile("isync" ::: "memory");
    }
    void unlink_page(u64 i)
    {
        m_ioptes[i] = 0;
        flush(&m_ioptes[i]);
        mapped_region *r = (mapped_region *)(u64)m_users[i];
        unsigned short next = m_links[2 * i + 1];
        m_users[i] = 0;
        if (i == next)
            r->m_single = true;
        else {
            unsigned short prev = m_links[2 * i];
            u64 first = r->m_first;
            m_links[2 * next] = prev;
            m_links[2 * prev + 1] = next;
            if (first == i) {
                r->m_single = false;
                r->m_first = prev;
            }
        }
    }
};

class io_id : public auto_release_object {
public:
    counted<lpar> m_owner;
    io_bus *m_bus;
    io_id *m_next;
    io_id *m_prev;
    u64 m_number;
    int m_busy;

    io_id(lpar *p) : m_owner(p) { }
    ~io_id();
};

class bus_partition : public auto_release_object {
public:
    lpar *m_lpar;
    io_bus *m_bus;
    partition_callback_node *m_node;
    io_segment *m_segments;
    io_id *m_ioids;

    bus_partition(u64 *status, lpar *p, io_bus *bus);
    ~bus_partition();
    void release_all(spin_lock::lock *g);
};

class io_bus {
public:
    char *m_regs;
    u64 m_index;
    int m_bits;
    lt_table m_ioids;
    lt_table m_segments;
    so_map<bus_partition> m_partitions;
    spin_lock m_lock;
    u64 *m_stes;

    io_bus(u64 *status, u64 index, char *regs, int bits);

    void report_exception(unsigned int source, u64 status);
    u64 reserve_segment(u64 *status, u64 first, u64 last);
    bus_partition *partition_record(u64 *status, lpar *p);
    void on_partition_event(lpar *p, int event);
    io_id *allocate_ioid(u64 *status, int track);
    void clear_ioid(io_id *id);
    u64 reserve_segment_at(u64 address);

    io_segment *segment(u64 n) { return *(io_segment **)&m_segments.at(n); }
    io_id *ioid(u64 n) { return *(io_id **)&m_ioids.at(n); }
    void flush_segment(u64 n)
    {
        __asm__ volatile("sync" ::: "memory");
        *(volatile u64 *)(m_regs + 2304) = (n << 28) | 1;
        __asm__ volatile("eieio" ::: "memory");
        while (*(volatile u64 *)(m_regs + 2304) & 1)
            ;
    }
};

extern io_bus **g_io_buses;
extern int g_io_bus_count;

template class segment_method<io_segment>;
template class partition_method<io_bus>;

void io_bus::report_exception(unsigned int source, u64 status)
{
    long st = *(long *)(m_regs + 2336);
    if (st >= 0)
        return;
    if (__builtin_expect(g_io_fault_message == 1, 0)) {
        console_puts("I/O exception: ");
        g_console.set_base(16);
        put_long(st);
        g_console.set_base(10);
        console_puts("\n");
        console_puts("\tv:      ");
        put_long((u64)st >> 63);
        console_puts("\n");
        console_puts("\te0:     ");
        put_long((st & 0x4000000000000000L) != 0);
        console_puts("\n");
        console_puts("\te1:     ");
        put_long((st & 0x4000000000000000L) != 0);
        console_puts("\n");
        console_puts("\tpage:   ");
        g_console.set_base(16);
        put_long(((u64)st >> 12) & 0x7FFFFFF);
        console_puts("\n");
        console_puts("\tw:      ");
        put_long((st & 0x800) != 0);
        console_puts("\n");
        console_puts("\tioid:   ");
        put_long(st & 0x7F);
        console_puts("\n");
    }
    *(long *)(m_regs + 2336) = 0;
}

void io_exception_handler(unsigned int source, u64 status, u64 arg)
{
    ((io_bus *)arg)->report_exception(source, status);
}

mapped_region::mapped_region(u64 *status, io_segment *s, memory_segment *m)
    : m_segment(s), m_memory(m)
{
    void *mem = std::malloc(sizeof(segment_callback_node) + sizeof(segment_method<io_segment>));
    auto_release_object *n = 0;
    if (mem != 0) {
        segment_callback_node *node = ::new (mem) segment_callback_node(
            &m->m_users, (segment_method<io_segment> *)0, s, &io_segment::on_region_event);
        n = node;
    }
    m_node = (segment_callback_node *)n;
    m_single = true;
    m_pad48 = 0;
    m_first = 0;
}

mapped_region *io_segment::find_region(u64 *status, u64 address)
{
    int shift = (address >> 42) & 0x3F;
    u64 mask = shift != 0 ? ~0UL << shift : 0xFFFFFC0000000000UL;
    u64 base = address & mask;
    for (;;) {
        so_map_entry<mapped_region> *e = m_regions.find(&base);
        if (e != 0) {
            memory_segment *m = e->m_value->m_memory.get();
            if (m->owned_by(t_partition) && address - base < m->m_size)
                return e->m_value;
            break;
        }
        memory_segment *m = segments_of(m_owner.get())->find(address, 0);
        if (m == 0)
            break;
        u64 st = 0;
        mapped_region *r = new (std::nothrow) mapped_region(&st, this, m);
        if (r == 0) {
            *status = 1;
            return 0;
        }
        if (st != 0) {
            *status = st;
            return 0;
        }
        mapped_region *ref = r;
        r->add_ref();
        int rc = m_regions.insert(&base, &ref);
        if (rc == 0 || rc == 1) {
            if (rc == 1) {
                r = 0;
                *status = 1;
            }
            if (ref != 0)
                ref->release();
            return r;
        }
        if (ref != 0)
            ref->release();
    }
    *status = SEGMENT_GOING;
    return 0;
}

mapped_region::~mapped_region()
{
    if (__builtin_expect(m_memory.get() != 0, 0) && __builtin_expect(m_node != 0, 0))
        m_memory->m_users.remove(m_node);
}

bus_partition::bus_partition(u64 *status, lpar *p, io_bus *bus)
    : m_lpar(p)
{
    if (p != 0)
        ((auto_release_object *)p)->add_ref();
    m_bus = bus;
    m_node = 0;
    m_segments = 0;
    m_ioids = 0;
    void *mem = std::malloc(sizeof(partition_callback_node) + sizeof(partition_method<io_bus>));
    auto_release_object *n = 0;
    if (mem != 0) {
        partition_callback_node *node = ::new (mem) partition_callback_node(
            &lists(p)->m_callbacks, (partition_method<io_bus> *)0, bus, &io_bus::on_partition_event);
        n = node;
    }
    m_node = (partition_callback_node *)n;
}

bus_partition::~bus_partition()
{
    if (__builtin_expect(m_node != 0, 1))
        lists(m_lpar)->m_callbacks.remove(m_node);
    if (m_lpar != 0)
        ((auto_release_object *)m_lpar)->release();
}

u64 io_segment::destroy()
{
    spin_lock::lock g(&m_lock);
    if (m_destroyed)
        return 7;
    m_destroyed = true;
    u64 *end = (u64 *)((char *)m_ioptes + 8 * (m_size >> m_shift));
    for (u64 *e = m_ioptes; e < end; e++) {
        __asm__ volatile("sync" ::: "memory");
        *(volatile u64 *)(m_regs + 2312) = (u64)e | 1;
        __asm__ volatile("eieio" ::: "memory");
        while (*(volatile u64 *)(m_regs + 2312) & 1)
            ;
        __asm__ volatile("isync" ::: "memory");
    }
    for (so_node *n = m_regions.first(); n != 0; n = m_regions.first()) {
        mapped_region *r = ((so_entry<mapped_region> *)n)->m_entry.m_value;
        if (r->m_node != 0)
            r->m_memory->m_users.remove(r->m_node);
        r->m_node = 0;
        memory_segment *m = r->m_memory.get();
        r->m_memory.m_ptr = 0;
        if (m != 0)
            m->release();
        m_regions.remove(&((so_entry<mapped_region> *)n)->m_entry.m_key);
    }
    lpar *o = m_owner.get();
    m_owner.m_ptr = 0;
    if (o != 0)
        ((auto_release_object *)o)->release();
    return 0;
}

io_id::~io_id()
{
    u64 n = m_number;
    if (n != ~0UL) {
        lt_table *t = &m_bus->m_ioids;
        io_id *slot = m_bus->ioid(n);
        if (slot != 0)
            slot->release();
        t->deallocate(n);
    }
}

u64 io_segment::put(u64 offset, u64 address, u64 ioid, u64 flags)
{
    if ((address & ((1UL << m_shift) - 1)) != 0)
        return IOPTE_MISALIGNED;
    if (offset >= m_size)
        return 6;
    u64 access = flags & 0xC000000000000000UL;
    mapped_region *r = 0;
    u64 st = 0;
    if (access != 0) {
        st = address & ((1UL << m_shift) - 1);
        r = find_region(&st, address);
        if (st != 0)
            return st;
    }
    spin_lock::lock g(&m_lock);
    if (m_destroyed)
        return 7;
    u64 i = offset >> m_shift;
    u64 real = 0;
    if (r != 0) {
        memory_segment *m = r->m_memory.get();
        spin_lock::lock mg((spin_lock *)((char *)m + 0x38));
        st = m->translate(t_partition, address - m->m_address, m_shift,
                          access == 0x4000000000000000UL ? 0 : 1, &real);
        if (st != 0)
            return st;
    }
    if (m_users[i] != 0)
        unlink_page(i);
    if (r != 0) {
        m_ioptes[i] = flags | ioid | real;
        m_users[i] = (u32)(u64)r;
        if (r->m_single) {
            r->m_first = i;
            r->m_single = false;
            m_links[2 * i] = i;
            m_links[2 * i + 1] = i;
        } else {
            u64 first = r->m_first;
            m_links[2 * i] = first;
            unsigned short next = m_links[2 * first + 1];
            m_links[2 * i + 1] = next;
            m_links[2 * first + 1] = i;
            m_links[2 * next] = i;
        }
    }
    flush(&m_ioptes[i]);
    return 0;
}

void io_segment::on_region_event(void *memory, void *arg)
{
    memory_segment *m = (memory_segment *)memory;
    u64 key = m->m_address;
    mapped_region *r = m_regions.get(&key).get();
    if (r == 0)
        return;
    spin_lock::lock g(&m_lock);
    spin_lock::lock mg((spin_lock *)((char *)m + 0x38));
    while (!r->m_single)
        unlink_page(r->m_first);
    mg.release();
    if (*((bool *)m + 0xa4)) {
        g.release();
        u64 k = m->m_address;
        m_regions.remove(&k);
    }
}

u64 io_bus::reserve_segment_at(u64 address)
{
    u64 n = address >> 28;
    u64 r = m_segments.reserve(n);
    if (r == 0)
        new (&m_segments.at(n)) io_segment *(0);
    return r;
}

u64 put_iopte_real(u64 bus, u64 address, u64 real, u64 ioid, u64 flags)
{
    if (bus >= (u64)g_io_bus_count)
        return (u32)LV1_NO_ENTRY;
    io_bus *b = g_io_buses[bus];
    if (address >= 1UL << b->m_bits || ioid > 0x7FF || (flags & 0x07FFFFFFFFFFF800UL) != 0)
        return (u32)-17;
    u64 n = address >> 28;
    io_segment *s = 0;
    if (!b->m_segments.is_available(n))
        s = b->segment(n);
    u64 r = s->put_real(address & 0xFFFFFFF, real, ioid, flags);
    if (r == IOPTE_MISALIGNED)
        return (u32)-17;
    if (r == SEGMENT_NO_ACCESS)
        return (u32)-23;
    if (r == SEGMENT_READ_ONLY)
        return (u32)-5;
    if (r == SEGMENT_GOING)
        return (u32)LV1_NO_ENTRY;
    if (r == 0)
        return 0;
    if (r == 6)
        return (u32)-17;
    return (u32)LV1_INTERNAL_ERROR;
}

u64 io_bus::reserve_segment(u64 *status, u64 first, u64 last)
{
    u64 n = 0;
    if (first == ~0UL) {
        if (m_segments.allocate(&n) != 0)
            return ~0UL;
        m_segments.at(n) = 0;
        if (n > 7) {
            io_segment *s = segment(n);
            if (s != 0)
                s->release();
            m_segments.deallocate(n);
            return ~0UL;
        }
        return n;
    }
    if (last > 128)
        last = 128;
    n = first;
    while (m_segments.reserve(n) != 0) {
        if (last != 0 && ++n >= last)
            return ~0UL;
    }
    m_segments.at(n) = 0;
    return n;
}

u64 put_iopte(u64 bus, u64 address, u64 real, u64 ioid, u64 flags, int check)
{
    if (bus >= (u64)g_io_bus_count)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    io_bus *b = g_io_buses[bus];
    if (address >= 1UL << b->m_bits)
        return LV1_STATUS(2, -17);
    if (ioid > 0x7FF)
        return LV1_STATUS(8, -17);
    if ((flags & 0x07FFFFFFFFFFF800UL) != 0)
        return LV1_STATUS(16, -17);
    lpar *p = t_partition;
    if (check) {
        io_id *id = 0;
        if (!b->m_ioids.is_available(ioid))
            id = b->ioid(ioid);
        if ((g_pci_share == 0 || ioid != 0) && ioid != 1 && !lists(p)->m_system &&
            (id == 0 || id->m_owner.get() != p))
            return LV1_STATUS(8, -5);
    }
    u64 n = address >> 28;
    if (b->m_segments.is_available(n))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    io_segment *s = b->segment(n);
    if (s == 0 || s->m_owner.get() != p)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 r = s->put(address & 0xFFFFFFF, real, ioid, flags);
    if (r == IOPTE_MISALIGNED)
        return LV1_STATUS(2, -17);
    if (r == SEGMENT_NO_ACCESS)
        return (u32)-23;
    if (r == SEGMENT_READ_ONLY)
        return LV1_STATUS(2, -5);
    if (r == SEGMENT_GOING)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (r == 0)
        return 0;
    if (r == 6)
        return LV1_STATUS(2, -17);
    return (u32)LV1_INTERNAL_ERROR;
}

void io_bus::clear_ioid(io_id *id)
{
    spin_lock::lock g(&m_lock);
    u64 n = (1UL << m_bits) >> 28;
    for (u64 i = 0; i != n; i++) {
        if (m_segments.is_available(i))
            continue;
        io_segment *s = segment(i);
        if (s == 0)
            continue;
        spin_lock::lock sg(&s->m_lock);
        u64 number = id->m_number;
        u64 pages = s->m_size >> s->m_shift;
        for (u64 j = 0; j != pages; j++)
            if ((s->m_ioptes[j] & 0x7FF) == number)
                s->unlink_page(j);
    }
}

void bus_partition::release_all(spin_lock::lock *g)
{
    io_segment *s;
    while ((s = m_segments) != 0) {
        g->release();
        u64 r = s->destroy();
        g->acquire();
        if (r != 0)
            break;
        m_bus->m_stes[s->m_number] = 0;
        m_bus->flush_segment(s->m_number);
        io_segment *&slot = *(io_segment **)&m_bus->m_segments.at(s->m_number);
        io_segment *old = slot;
        slot = 0;
        if (old != 0)
            old->release();
        io_segment *next = s->m_next;
        if (s == next)
            m_segments = 0;
        else {
            next->m_prev = s->m_prev;
            s->m_prev->m_next = next;
            if (m_segments == s)
                m_segments = next;
        }
        s->release();
    }
    io_id *id;
    while ((id = m_ioids) != 0) {
        g->release();
        int busy = __sync_lock_test_and_set(&id->m_busy, 1);
        m_bus->clear_ioid(id);
        g->acquire();
        if (busy != 0)
            break;
        io_id *&slot = *(io_id **)&m_bus->m_ioids.at(id->m_number);
        io_id *old = slot;
        slot = 0;
        if (old != 0)
            old->release();
        io_id *next = id->m_next;
        if (id == next)
            m_ioids = 0;
        else {
            id->m_prev->m_next = next;
            id->m_next->m_prev = id->m_prev;
            if (m_ioids == id)
                m_ioids = next;
        }
        id->release();
    }
    lists(m_lpar)->m_callbacks.remove(m_node);
    lpar *p = m_lpar;
    m_lpar = 0;
    m_node = 0;
    if (p != 0)
        ((auto_release_object *)p)->release();
}

void io_bus::on_partition_event(lpar *p, int event)
{
    if (event != 3)
        return;
    u64 key = *(u64 *)((char *)p + 0x50);
    so_map_entry<bus_partition> *e = m_partitions.find(&key);
    if (e == 0)
        return;
    bus_partition *r = e->m_value;
    if (r == 0)
        return;
    u64 k = *(u64 *)((char *)p + 0x50);
    if (m_partitions.remove(&k) != 0)
        return;
    spin_lock::lock g(&m_lock);
    r->release_all(&g);
}

bus_partition *io_bus::partition_record(u64 *status, lpar *p)
{
    if (*status != 0)
        return 0;
    for (;;) {
        u64 key = p->m_entry.m_id;
        bus_partition *r = m_partitions.get(&key).get();
        if (__builtin_expect(r != 0, 0))
            return r;
        int state = p->m_state;
        if (__builtin_expect(state < 0, 0) || __builtin_expect(state > 3, 0)) {
            *status = 7;
            return 0;
        }
        bus_partition *n = new (std::nothrow) bus_partition(status, p, this);
        if (__builtin_expect(n == 0, 0)) {
            *status = 1;
            return 0;
        }
        if (__builtin_expect(*status != 0, 0))
            return 0;
        bus_partition *ref = n;
        n->add_ref();
        u64 k = p->m_entry.m_id;
        long rc = m_partitions.insert(&k, &ref);
        if (__builtin_expect(rc == 1, 0)) {
            *status = 1;
            if (ref != 0)
                ref->release();
            return 0;
        }
        if (rc == 0)
            on_partition_event(p, 0);
        if (ref != 0)
            ref->release();
    }
}

io_id *io_bus::allocate_ioid(u64 *status, int track)
{
    io_id *result = 0;
    if (*status != 0)
        return result;
    u64 n = ~0UL;
    lpar *p = t_partition;
    u64 rc = m_ioids.allocate(&n);
    if (rc == 0)
        new (&m_ioids.at(n)) ref<io_id>();
    *status = rc;
    io_id *id = new (std::nothrow) io_id(p);
    if (id == 0) {
        *status = 1;
        return result;
    }
    id->m_number = n;
    id->m_busy = 0;
    id->m_bus = this;
    id->m_next = 0;
    id->m_prev = 0;
    if (track) {
        bus_partition *r = partition_record(status, p);
        if (r == 0) {
            *status = 1;
            return result;
        }
        if (*status != 0)
            return result;
        spin_lock::lock g(&m_lock);
        id->add_ref();
        io_id *first = r->m_ioids;
        if (first != 0) {
            io_id *prev = first->m_prev;
            id->m_next = first;
            id->m_prev = prev;
            first->m_prev = id;
            prev->m_next = id;
        } else {
            r->m_ioids = id;
            id->m_prev = id;
            id->m_next = id;
        }
    }
    id->add_ref();
    io_id *&slot = *(io_id **)&m_ioids.at(id->m_number);
    io_id *old = slot;
    slot = id;
    if (old != 0)
        old->release();
    result = id;
    return result;
}

u64 allocate_bus_ioid(u64 bus, u64 *ioid)
{
    if (bus >= (u64)g_io_bus_count)
        return (u32)LV1_NO_ENTRY;
    u64 st = 0;
    io_id *id = g_io_buses[bus]->allocate_ioid(&st, 0);
    if (st != 0)
        return (u32)LV1_RESOURCE_SHORTAGE;
    *ioid = id->m_number;
    return 0;
}

void lv1_allocate_ioid(hvcall_frame *f)
{
    u64 bus = f->in[0];
    u64 st;
    if (bus >= (u64)g_io_bus_count)
        st = LV1_STATUS(1, LV1_NO_ENTRY);
    else {
        u64 err = 0;
        io_id *id = g_io_buses[bus]->allocate_ioid(&err, 1);
        st = (u32)LV1_RESOURCE_SHORTAGE;
        if (err == 0) {
            f->out[1] = id->m_number;
            st = 0;
        }
    }
    f->out[0] = st;
}

void lv1_put_iopte(hvcall_frame *f)
{
    f->out[0] = put_iopte(f->in[0], f->in[1], f->in[2], f->in[3], f->in[4], 1);
}

u64 release_ioid(u64 bus, u64 ioid)
{
    if (bus >= (u64)g_io_bus_count)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    io_bus *b = g_io_buses[bus];
    if (ioid > 0x7FF)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    io_id *id = 0;
    if (ioid <= b->m_ioids.last_id() && !b->m_ioids.is_available(ioid))
        id = b->ioid(ioid);
    if ((g_pci_share != 0 && ioid == 0) || ioid == 1)
        return LV1_STATUS(2, -9);
    if (id == 0)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    lpar *p = id->m_owner.get();
    if (p != t_partition)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (p != 0) {
        u64 st = 0;
        bus_partition *r = b->partition_record(&st, p);
        if (r == 0)
            return (u32)LV1_RESOURCE_SHORTAGE;
        if (__sync_lock_test_and_set(&id->m_busy, 1) != 0)
            return LV1_STATUS(2, LV1_NO_ENTRY);
        io_id *&slot = *(io_id **)&b->m_ioids.at(id->m_number);
        io_id *old = slot;
        slot = 0;
        if (old != 0)
            old->release();
        b->clear_ioid(id);
        spin_lock::lock g(&b->m_lock);
        io_id *next = id->m_next;
        if (id == next)
            r->m_ioids = 0;
        else {
            id->m_prev->m_next = next;
            id->m_next->m_prev = id->m_prev;
            if (r->m_ioids == id)
                r->m_ioids = next;
        }
        id->release();
        return 0;
    }
    if (__sync_lock_test_and_set(&id->m_busy, 1) != 0)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    io_id *&slot = *(io_id **)&b->m_ioids.at(id->m_number);
    io_id *old = slot;
    slot = 0;
    if (old != 0)
        old->release();
    b->clear_ioid(id);
    return 0;
}

void lv1_release_ioid(hvcall_frame *f)
{
    f->out[0] = release_ioid(f->in[0], f->in[1]);
}

u64 release_io_segment(u64 bus, u64 address, int check, int keep)
{
    if (bus >= (u64)g_io_bus_count)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    io_bus *b = g_io_buses[bus];
    if (address >= 1UL << b->m_bits)
        return LV1_STATUS(2, -17);
    if ((address & 0xFFFFFFF) != 0)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 n = address >> 28;
    if (b->m_segments.is_available(n))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    io_segment *s = b->segment(n);
    if (s == 0)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    lpar *owner = s->m_owner.get();
    if (check && t_partition != owner)
        return LV1_STATUS(2, -5);
    if (s->destroy() != 0)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    b->m_stes[n] = 0;
    b->flush_segment(n);
    io_segment *&slot = *(io_segment **)&b->m_segments.at(n);
    io_segment *old = slot;
    slot = 0;
    if (old != 0)
        old->release();
    bus_partition *r = 0;
    if (owner != 0) {
        u64 key = *(u64 *)((char *)owner + 0x50);
        so_map_entry<bus_partition> *e = b->m_partitions.find(&key);
        if (e == 0 || (r = e->m_value) == 0)
            return 0;
    }
    spin_lock::lock g(&b->m_lock);
    u64 number = __sync_lock_test_and_set(&s->m_number, ~0UL);
    if (number != ~0UL && keep == 0) {
        io_bus *sb = s->m_bus;
        io_segment *other = sb->segment(number);
        if (other != 0)
            other->release();
        sb->m_segments.deallocate(number);
    }
    if (r != 0) {
        io_segment *next = s->m_next;
        if (s == next)
            r->m_segments = 0;
        else {
            next->m_prev = s->m_prev;
            s->m_prev->m_next = next;
            if (r->m_segments == s)
                r->m_segments = next;
        }
    }
    s->release();
    return 0;
}

void lv1_release_io_segment(hvcall_frame *f)
{
    f->out[0] = release_io_segment(f->in[0], f->in[1], 1, 0);
}

io_bus::io_bus(u64 *status, u64 index, char *regs, int bits)
    : m_regs(regs), m_index(index), m_bits(bits),
      m_ioids(status, 8, 6, std::max(thread_count(), 6)),
      m_segments(status, 8, 6, std::max(thread_count(), 6))
{
    if (*status == 0)
        *status = *(u64 *)((char *)&m_partitions + 0x10);
    m_stes = 0;
    m_lock.m_word = 0;
    if (*status != 0)
        return;
    u64 size = 1UL << (bits - 25);
    g_io_buses[index] = this;
    void *stes = 0;
    if (posix_memalign(&stes, size > 0x1000 ? size : 0x1000, size) < 0) {
        *status = 1;
        return;
    }
    m_stes = (u64 *)stes;
    memset_stub(stes, 0, size);
    u64 line = 1UL << dcache_line_shift();
    for (char *p = (char *)stes; p < (char *)stes + size; p += line)
        __asm__ volatile("dcbst 0,%0" : : "r"(p));
    for (u64 i = 0; i != 2; i++)
        if (m_ioids.reserve(i) == 0)
            m_ioids.at(i) = 0;
    __asm__ volatile("sync" ::: "memory");
    *(volatile u64 *)(regs + 2328) = (bits - 28) | (u64)stes | 0x8000000000000800UL;
    __asm__ volatile("sync" ::: "memory");
    u32 pvr;
    __asm__ volatile("mfpvr %0" : "=r"(pvr));
    if ((unsigned short)pvr - 256U <= 1) {
        *(volatile u64 *)(regs + 2352) |= 0x1000000000000000UL;
        __asm__ volatile("sync" ::: "memory");
    }
}

void io_space_init()
{
    char *ioc = ioc_registers(loader_params());
    char *regs = ioc + 0x510000;
    *(u64 *)(ioc + 0x512010) = 0xFFFFFFFF0000F000UL;
    *(u64 *)(ioc + 0x513010) = 0xFFFFFFFF0000F000UL;
    loader_param_get(loader_params(), "sys.pci.share", &g_pci_share);
    loader_param_get(loader_params(), "sys.lv1.iofaultmsg", &g_io_fault_message);
    g_io_bus_count = 1;
    io_bus **buses = (io_bus **)std::malloc(8);
    __builtin_memset(buses, 0, 8);
    *(u64 *)(regs + 7168) |= 0x800000000000UL;
    g_io_buses = buses;
    u64 st = 0;
    io_bus *b = new (std::nothrow) io_bus(&st, 0, regs, 35);
    if (b == 0 || st != 0)
        configuration_error("memory_shortage");
    unsigned int n = cpu_count();
    for (unsigned int i = 0; i != n; i++)
        set_irq_handler(0, 16, (void *)io_exception_handler, b);
    *(u64 *)(b->m_regs + 2344) = 0x6000000000000000UL;
    *(u64 *)(regs - 25456) |= 0x8001;
}

io_segment::io_segment(u64 *status, io_bus *bus, lpar *owner, int shift, u64 size,
                       u64 number, u64 last, bool fixed)
    : m_bus(bus), m_owner(owner), m_number(~0UL), m_size(size), m_regs(bus->m_regs),
      m_shift(shift)
{
    m_users = 0;
    m_pool = t_page_pool;
    m_users_paged = false;
    m_next = 0;
    m_prev = 0;
    m_lock.m_word = 0;
    m_ioptes = 0;
    m_links = 0;
    m_destroyed = false;
    m_ioptes_paged = false;
    m_links_paged = false;
    m_fixed = fixed;
    if (*status != 0)
        return;
    if (fixed) {
        if (bus->m_segments.is_available(number))
            number = ~0UL;
        m_number = number;
    } else
        m_number = bus->reserve_segment(status, number, last);
    if (m_number == ~0UL) {
        *status = IOSEG_NO_SLOT;
        return;
    }
    u64 pages = m_size >> m_shift;
    u64 tsize = table_size();
    void *ioptes = 0;
    if (tsize != 0 && (tsize & -tsize) == tsize) {
        m_ioptes_paged = true;
        ioptes = allocate_pages(m_pool, 64 - cntlzd(tsize - 1));
        if (ioptes == 0)
            goto fail;
    } else if (posix_memalign(&ioptes, 4096, tsize) < 0)
        goto fail;
    {
        u64 lsize = 4 * pages;
        void *links;
        if (lsize > 0xFFF && (lsize & -lsize) == lsize) {
            m_links_paged = true;
            links = allocate_pages(m_pool, 64 - cntlzd(lsize - 1));
        } else
            links = std::malloc(lsize);
        if (links == 0)
            goto fail;
        void *users;
        if (lsize > 0xFFF && (lsize & -lsize) == lsize) {
            m_users_paged = true;
            users = allocate_pages(m_pool, 64 - cntlzd(lsize - 1));
        } else
            users = std::malloc(lsize);
        if (users == 0)
            goto fail;
        memset_stub(ioptes, 0, table_size());
        memset_stub(links, 0, 4 * (m_size >> m_shift));
        memset_stub(users, 0, 4 * (m_size >> m_shift));
        m_links = (unsigned short *)links;
        m_users = (u32 *)users;
        m_ioptes = (u64 *)ioptes;
        u64 line = 1UL << dcache_line_shift();
        for (char *p = (char *)ioptes; p < (char *)ioptes + table_size(); p += line)
            __asm__ volatile("dcbst 0,%0" : : "r"(p));
        __asm__ volatile("sync" ::: "memory");
        return;
    }
fail:
    *status = 1;
    free_tables();
}

u64 allocate_io_segment(int arg, lpar *owner, u64 bus, u64 size, u64 shift,
                        u64 number, u64 last, bool fixed, u64 *address)
{
    if (bus >= (u64)g_io_bus_count)
        return arg_status(arg, LV1_NO_ENTRY);
    io_bus *b = g_io_buses[bus];
    if (size >= 1UL << b->m_bits || size > 0x10000000)
        return arg_status(arg + 1, -17);
    if (shift > 28 || !valid_page_shift(shift))
        return arg_status(arg + 2, -17);
    reclaim_all();
    u64 st = 0;
    io_segment *s = new (std::nothrow) io_segment(&st, b, owner, shift, size, number, last, fixed);
    if (s == 0 || st == 1)
        return (u32)LV1_RESOURCE_SHORTAGE;
    if (st == IOSEG_NO_SLOT)
        return (u32)-9;
    if (owner != 0) {
        bus_partition *r = b->partition_record(&st, owner);
        if (r == 0 || st == 1)
            return (u32)LV1_RESOURCE_SHORTAGE;
        spin_lock::lock g(&b->m_lock);
        s->add_ref();
        io_segment *first = r->m_segments;
        if (first != 0) {
            io_segment *prev = first->m_prev;
            s->m_next = first;
            s->m_prev = prev;
            first->m_prev = s;
            prev->m_next = s;
        } else {
            r->m_segments = s;
            s->m_prev = s;
            s->m_next = s;
        }
    } else {
        spin_lock::lock g(&b->m_lock);
        s->add_ref();
    }
    u64 n = s->m_number;
    b->m_stes[n] = (((shift - 12) >> 1) + 1) | (u64)s->m_ioptes |
                   32 * ((s->table_size() >> 12) - 1) | 0x8000000000000000UL;
    __asm__ volatile("sync" ::: "memory");
    s->add_ref();
    io_segment *&slot = *(io_segment **)&b->m_segments.at(n);
    io_segment *old = slot;
    slot = s;
    if (old != 0)
        old->release();
    *address = n << 28;
    return 0;
}

void lv1_allocate_io_segment(hvcall_frame *f)
{
    f->out[0] = allocate_io_segment(1, t_partition, f->in[0], f->in[1], f->in[2],
                                    ~0UL, ~0UL, false, &f->out[1]);
}

u64 allocate_io_segment_at(u64 address, u64 length, u64 bus, u64 size, u64 shift, u64 *out)
{
    if ((address & 0xFFFFFFF) != 0)
        return (u32)-17;
    u64 last = 0;
    if (length != 0)
        last = (address + length) >> 28;
    return allocate_io_segment(2, 0, bus, size, shift, address >> 28, last, false, out);
}

static inline lpar *find_partition(u64 id)
{
    lpar *p = 0;
    if (id <= g_partition_table->bucket_offset(g_partition_table->count - 1)
                  + g_partition_table->bucket_extent(g_partition_table->count - 1) - 1
        && !g_partition_table->is_available(id))
        p = (lpar *)g_partition_table->at(id);
    return p;
}

u64 allocate_partition_io_segment_at(u64 lpar, u64 address, u64 length, u64 bus, u64 size,
                                     u64 shift, bool fixed, u64 *out)
{
    class lpar *p = find_partition(lpar);
    if (p == 0 || __builtin_expect((int)p->m_state < 0, 0) || __builtin_expect((int)p->m_state > 3, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if ((address & 0xFFFFFFF) != 0)
        return (u32)-17;
    u64 last = 0;
    if (length != 0)
        last = (address + length) >> 28;
    return allocate_io_segment(2, p, bus, size, shift, address >> 28, last, fixed, out);
}

u64 allocate_partition_io_segment(u64 lpar, u64 bus, u64 size, u64 shift, u64 *out)
{
    class lpar *p = find_partition(lpar);
    if (p == 0 || __builtin_expect((int)p->m_state < 0, 0) || __builtin_expect((int)p->m_state > 3, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return allocate_io_segment(2, p, bus, size, shift, ~0UL, ~0UL, false, out);
}

io_segment::~io_segment()
{
    bool fixed = m_fixed;
    u64 n = swap_u64(&m_number, ~0UL);
    if (__builtin_expect(n != ~0UL, 1) && !fixed) {
        lt_table *t = &m_bus->m_segments;
        io_segment *s = *(io_segment **)&t->find(n);
        if (s != 0)
            s->release();
        t->deallocate(n);
    }
    free_tables();
}

void io_segment::free_tables()
{
    if (m_ioptes != 0) {
        if (m_ioptes_paged)
            free_pages(m_pool, (u64)m_ioptes, 64 - cntlzd(table_size() - 1));
        else
            std::free(m_ioptes);
    }
    if (m_links != 0) {
        if (m_links_paged)
            free_pages(m_pool, (u64)m_links, 64 - cntlzd(4 * (m_size >> m_shift) - 1));
        else
            std::free(m_links);
    }
    if (m_users != 0) {
        if (m_users_paged)
            free_pages(m_pool, (u64)m_users, 64 - cntlzd(4 * (m_size >> m_shift) - 1));
        else
            std::free(m_users);
    }
}

static hvcall_entry s_io_hvcalls[] = {
    { 116, lv1_allocate_io_segment },
    { 118, lv1_allocate_ioid },
    { 117, lv1_release_io_segment },
    { 119, lv1_release_ioid },
    { 15, lv1_put_iopte },
};

void register_io_hvcalls()
{
    register_hvcalls(5, s_io_hvcalls);
}
