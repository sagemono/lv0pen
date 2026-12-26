#define VAS_UNIT
#define VAS_HELD_FROM_REF
#define SO_HASH_SWAP_ASM
#include "vas.h"
#include "event_port.h"
#include "ppe_context.h"
#include "console.h"
#include "addr_pair.h"
#include "rw_spin_lock.h"
#include "spe_hw.h"
#include "unit_static.h"

extern const u32 g_so_key_bits;

extern u64 g_attach_bitmap[];
spin_lock g_attach_bitmap_lock;

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
static address_space_unit s_address_space_unit;

#define HTAB_ENTRY_LOCKED       0x00DC817DB6321201UL
#define HTAB_ENTRY_MISALIGNED   0x00DC817DB6321202UL
#define HTAB_TOO_LARGE          0x00DC817DB6321203UL
#define SEGMENT_GOING           0x997997D2B58E3C01UL

class region_listener_node : public auto_release_object {
public:
    u64 m_next;

    template <class C, class A1, class A2>
    region_listener_node(lf_list *l, C *, A1 a1, A2 a2)
    {
        m_next = 0;
        new (this + 1) C(a1, a2);
        l->push((lf_node *)this);
    }
    virtual ~region_listener_node();
    region_callback *callback() { return (region_callback *)(this + 1); }

    static void *operator new(unsigned long n, unsigned long extra) throw()
    {
        return std::malloc(n + extra);
    }
};

class vas;

class region_attachment : public auto_release_object {
public:
    memory_region *m_region;
    auto_release_object *m_r38;
    lf_node *m_node;
    u64 m_generation;
    int m_index;

    region_attachment(u64 *status, memory_region *r, vas *obj, void (vas::*fn)(memory_region *));
    ~region_attachment();
    void detach();
};

class vas_holder {
public:
    vas *m_vas;

    vas_holder() : m_vas(0) { }
};

class vas_coobjects {
public:
    static vas_holder *associated_coobject(address_space *as)
    {
        u64 a, b;
        ADDR_PAIR(a, b, sym_600530, sym_600530b);
        return (vas_holder *)((u64)as->m_data + a - b);
    }
    static void construct(u64 &status, address_space *as);
    static void destruct(address_space *as);
};

static inline u32 attach_hash(u64 key)
{
    return (u32)key & ~g_so_key_bits;
}

static inline void set_counted(ref<auto_release_object> *r, auto_release_object *p)
{
    r->m_ptr = 0;
    if (p != 0)
        p->add_ref();
    swap_pointer(&r->m_ptr, p);
}

static inline so_position locate_new(so_hash *t, u32 h, u32 rkey)
{
    return t->find(t->bucket(h, false), rkey);
}

static inline so_position locate(so_hash *t, u32 h, u32 rkey)
{
    return t->find(t->bucket(h, true), rkey);
}

addr_entry *attach_map::find(u64 *key)
{
    u64 h = *key & ~(u64)g_so_key_bits;
    u32 rkey = reverse_bits(h) | 1;
    so_position pos = locate(this, h, rkey);
    if (pos.link == 0)
        return 0;
    for (;;) {
        addr_node *n = (addr_node *)(pos.cur & ~1UL);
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
        pos = locate(this, h, rkey);
        continue;
    restart:
        pos = locate(this, h, rkey);
    }
}

u64 vas::find_slot(u64 group, u64 mask, u64 value, u64 *v, bool *found)
{
    u64 want = *v;
    u64 groups = (((u64)1 << m_htab_order) - 1 & ~0x7FUL) >> 4;
    u64 avpn = want & ~0x7FUL;
    u64 *ptes = (u64 *)m_space.m_ptr->m_htab;
    u64 slot;
    bool secondary;
    long i;
    for (i = 0; i < 16; i++) {
        secondary = i > 7;
        slot = secondary ? i + (groups ^ group) - 8 : i + group;
        if ((ptes[slot * 2] & ~0x7FUL) == avpn && secondary == ((ptes[slot * 2] & 2) != 0))
            goto found_it;
    }
    if (!(want & 1)) {
        *found = false;
        return 0;
    }
    for (i = 0; i < 16; i++) {
        secondary = i > 7;
        slot = secondary ? i + (groups ^ group) - 8 : i + group;
        if (!(ptes[slot * 2] & 1))
            goto found_it;
    }
    u64 start;
    do
        __asm__ volatile("mftb %0" : "=r"(start));
    while (__builtin_expect((u32)start == 0, 0));
    for (i = 0; i < 16; i++) {
        long j = (start + i) & 15;
        secondary = j > 7;
        slot = secondary ? j + (groups ^ group) - 8 : j + group;
        if (((value ^ ptes[slot * 2]) & mask) == 0)
            goto found_it;
    }
    *found = false;
    return 0;
found_it:
    if (secondary)
        *v = want | 2;
    *found = true;
    return slot;
}

void region_attachment::detach()
{
    lf_node *n = m_node;
    if (__builtin_expect(n != 0, 1)) {
        memory_region *&slot = m_region;
        slot->m_listeners.remove(n);
        memory_region *r = slot;
        slot = 0;
        m_node = 0;
        if (r != 0)
            r->release();
    }
    int i = m_index;
    if (i != 0) {
        spin_lock::guard guard(&g_attach_bitmap_lock);
        g_attach_bitmap[i / 64] &= ~((u64)1 << (63 - i % 64));
    }
}

#define ATTACH_MAP_STEP                         \
    switch (so_iterator_next(&pos)) {           \
    case 0:                                     \
        continue;                               \
    case 2:                                     \
        goto restart;                           \
    default:                                    \
        return rc;                              \
    }

long attach_map::remove(u64 *key)
{
    u64 h = *key & ~(u64)g_so_key_bits;
    u32 rkey = reverse_bits(h) | 1;
    long rc = 3;
    so_position pos = locate(this, h, rkey);
    if (pos.link == 0)
        return 3;
    for (;;) {
        addr_node *n = (addr_node *)(pos.cur & ~1UL);
        if (n == 0 || n->so_node::m_key > rkey)
            return rc;
        u64 next = n->m_next;
        int marked = next & 1;
        if (marked && cas64(pos.link, (u64)n, next & ~1UL) == (u64)n) {
            n->release();
            pos = locate(this, h, rkey);
            continue;
        }
        if (n->so_node::m_key != rkey)
            ATTACH_MAP_STEP
        u64 ek = n->m_entry.m_key;
        u64 kk = *(volatile u64 *)key;
        if (ek != kk)
            ATTACH_MAP_STEP
        {
            u64 cur = n->m_next;
            u64 succ = cur & ~1UL;
            if (cur != (succ | 1)) {
                if (cas64(&n->m_next, cur, succ | 1) != cur) {
                    pos = locate(this, h, rkey);
                    continue;
                }
                rc = 0;
            }
            if (cas64(pos.link, (u64)n, succ) == (u64)n) {
                n->release();
                removed();
                return rc;
            }
            pos = locate(this, h, rkey);
            continue;
        }
    restart:
        pos = locate(this, h, rkey);
    }
}

void vas::detach(memory_region *r)
{
    u64 key = r->m_key;
    addr_entry *n = m_attached.find(&key);
    if (n == 0)
        return;
    region_attachment *a = (region_attachment *)n->m_value.get();
    if (a != 0) {
        a->detach();
        n->m_value = 0;
    }
    m_attached.remove(&key);
}

class attach_node : public so_node {
public:
    addr_entry m_entry;

    ~attach_node() { }
};

long attach_map::insert(u64 *key, ref<auto_release_object> *value)
{
    u32 h = attach_hash(*key);
    u32 rkey = reverse_bits(h) | 1;
retry:
    so_position pos = so_hash::find(bucket(h, false), rkey);
    if (pos.link == 0)
        goto retry;
    addr_node *n = (addr_node *)(pos.cur & ~1UL);
    for (;;) {
        bool here = __builtin_expect(n == 0, 0) || __builtin_expect(rkey < n->so_node::m_key, 1);
        if (here) {
            attach_node *e = new (std::nothrow) attach_node;
            if (e == 0)
                return 1;
            e->m_next = (u64)n;
            e->so_node::m_key = rkey;
            e->m_entry.m_key = *key;
            set_counted(&e->m_entry.m_value, value->get());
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
            n = (addr_node *)(pos.cur & ~1UL);
            break;
        case 2:
            pos = locate_new(this, h, rkey);
            break;
        }
    }
}

region_listener_node::~region_listener_node()
{
    callback()->~region_callback();
}

void vas::load_into(spe_hw *spe)
{
    rw_spin_lock::reader_lock guard(&m_space.m_ptr->m_rw_lock);
    ((u64 *)spe->m_priv1)[0x400 / 8] = (m_htab_order - 18L) | (u64)m_space.m_ptr->m_htab;
    spe->set_allocation(m_lp_sizes);
    ((u64 *)spe->m_priv1)[1] = m_space.m_ptr->m_lpid;
}

void vas::read_entries(u64 index, u64 *out)
{
    rw_spin_lock::reader_lock guard(&m_space.m_ptr->m_rw_lock);
    u64 r = 0;
    u64 *pte = ptes() + index * 2;
    for (int i = 0; i < 4; i++) {
        out[i] = pte[i * 2];
        r = r << 16 | ((unsigned short *)&pte[i * 2 + 1])[3];
    }
    out[4] = r;
}

void vas_coobjects::construct(u64 &status, address_space *as)
{
    new (associated_coobject(as)) vas_holder;
}

void vas::invalidate(u64 vsid, u64 va, int page_shift, u64 size)
{
    bool small = page_shift == 12;
    int lp = 0;
    if (page_shift > 12) {
        for (int i = 0; i < m_lp_count; i++) {
            if (page_shift == (unsigned char)(m_lp_sizes >> (56 - i * 8)))
                break;
            lp++;
        }
    }
    u64 page = 1L << page_shift;
    u64 next = va + page;
    u64 a = va;
    for (u64 n = size; n != 0; n -= page) {
        u64 groups = (1L << (m_htab_order - 7)) - 1;
        u64 v = vsid << 48 | ((a >> 16) & ~0x7FUL);
        u64 group = ((a >> page_shift) & groups & ((1L << (28 - page_shift)) - 1)) ^ (groups & (v >> 12));
        u64 slot = group * 8;
        rw_spin_lock::writer_lock guard(&m_space.m_ptr->m_rw_lock);
        u64 want = small ? v | 1 : v | 5;
        u64 *pte = ptes() + slot * 2;
        for (int i = 0; i < 8; i++, pte += 2) {
            if ((pte[0] & ~0x78UL) == want) {
                if (small)
                    pte[0] = 0;
                else if (lp_index(pte[1]) == lp)
                    pte[0] = 0;
            }
        }
        want |= 2;
        pte = ptes() + ((slot ^ (htab_entries() - 1 & ~7UL)) * 2);
        for (int i = 0; i < 8; i++, pte += 2) {
            if ((pte[0] & ~0x78UL) == want) {
                if (small)
                    pte[0] = 0;
                else if (lp_index(pte[1]) == lp)
                    pte[0] = 0;
            }
        }
        a += page;
        vsid += next == 0;
        next += page;
    }
    __asm__ volatile("ptesync" ::: "memory");
    u64 large = va + (1L << (lp + 12)) - 4096;
    for (u64 n = size; n != 0; n -= page, va += page, large += page) {
        if (small)
            __asm__ volatile("tlbie %0" : : "r"(va & 0x0000FFFFFFFFF000UL) : "memory");
        else
            __asm__ volatile("tlbie %0,1" : : "r"(large & 0x0000FFFFFFFFF000UL) : "memory");
    }
    __asm__ volatile("eieio\n\ttlbsync\n\tptesync" ::: "memory");
}

void vas_coobjects::destruct(address_space *as)
{
    associated_coobject(as);
}

vas *current_vas()
{
    address_space *as = t_context_data.m_owner->m_space;
    if (__builtin_expect(as == lv1_address_space(), 0))
        return 0;
    return vas_coobjects::associated_coobject(as)->m_vas;
}

region_attachment::region_attachment(u64 *status, memory_region *r, vas *obj,
                                     void (vas::*fn)(memory_region *))
{
    m_region = r;
    if (r != 0)
        r->add_ref();
    m_r38 = 0;
    void *mem = std::malloc(sizeof(region_listener_node) + sizeof(region_method<vas>));
    auto_release_object *n = 0;
    if (mem != 0) {
        region_listener_node *node = ::new (mem)
            region_listener_node(&r->m_listeners, (region_method<vas> *)0, obj, fn);
        n = node;
    }
    m_node = (lf_node *)n;
    m_generation = 0;
    m_index = 0;
    int ok = *status == 0;
    if (__builtin_expect(ok, 1) && m_node == 0) {
        *status = 1;
        return;
    }
    if (!ok)
        return;
    reclaim_all();
    spin_lock::guard guard(&g_attach_bitmap_lock);
    for (int i = 0; i < 4; i++) {
        u64 w = g_attach_bitmap[i];
        if (__builtin_expect(w != ~0UL, 0)) {
            u64 bit = (w + 1) & ~w;
            g_attach_bitmap[i] = w | bit;
            m_index = i * 64 + __builtin_clzl(bit);
            break;
        }
    }
    if (m_index == 0)
        *status = 1;
}

vas::vas(u64 *status, lpar *p, int htab_order, int lp_count, u64 lp_sizes)
    : lpar_object(status, g_memory_region_class, p, 0),
      m_pool(t_page_pool), m_lp_sizes(lp_sizes),
      m_group_mask((((u64)1 << htab_order) >> 7) - 1),
      m_lp_count(lp_count), m_htab_order(htab_order),
      m_space(new (std::nothrow) address_space(status, htab_order, lp_count, lp_sizes)),
      m_cursor(0), m_owners(0), m_state(0)
{
    if (__builtin_expect(*status == 0, 1)) {
        vas_coobjects::associated_coobject(m_space.get())->m_vas = this;
        if (__builtin_expect(htab_order > 20, 0)) {
            *status = HTAB_TOO_LARGE;
        } else {
            m_owners = (unsigned char *)allocate_pages(m_pool,
                                                       64 - cntlzd((1L << (htab_order - 4)) - 1));
            if (__builtin_expect(m_owners == 0, 0))
                *status = 1;
        }
    }
}

long vas::create(lpar *p, int htab_order, int lp_count, u64 lp_sizes, vas **out)
{
    u64 status = 0;
    vas *v = new (std::nothrow) vas(&status, p, htab_order, lp_count, lp_sizes);
    long rc = 1;
    if (v != 0) {
        rc = status;
        if (!__builtin_expect(rc != 0, 0))
            *out = v;
    }
    return rc;
}

region_attachment::~region_attachment()
{
    detach();
    if (m_r38 != 0)
        m_r38->release();
    if (m_region != 0)
        m_region->release();
}

held attach_map::get(u64 *key)
{
    u32 h = attach_hash(*key);
    u32 rkey = reverse_bits(h) | 1;
retry:
    so_position pos = so_hash::find(bucket(h, true), rkey);
    if (pos.link == 0)
        goto retry;
    for (;;) {
        addr_node *n = (addr_node *)(pos.cur & ~1UL);
        if (n == 0 || rkey < n->so_node::m_key)
            return held(0);
        if (rkey == n->so_node::m_key && n->m_entry.m_key == *key)
            return held(n->m_entry.m_value);
        switch (so_iterator_next(&pos)) {
        case 1:
            return held(0);
        case 2:
            pos = locate(this, h, rkey);
        }
    }
}

region_attachment *vas::attachment(u64 *status, u64 address)
{
    unsigned int shift = (address >> 42) & 63;
    u64 mask = shift != 0 ? -1UL << shift : -1UL << 42;
    u64 key = address & mask;
    for (;;) {
        addr_entry *n = m_attached.find(&key);
        if (n != 0) {
            region_attachment *a = (region_attachment *)n->m_value.get();
            if (a == 0) {
                *status = SEGMENT_GOING;
                return 0;
            }
            if (address - key >= a->m_region->m_size) {
                *status = SEGMENT_GOING;
                return 0;
            }
            return a;
        }
        memory_region *r = segments_of(m_owner.get())->get_containing(address, false);
        if (r == 0) {
            *status = SEGMENT_GOING;
            return 0;
        }
        u64 st = 0;
        region_attachment *a = new (std::nothrow) region_attachment(&st, r, this, &vas::on_region);
        if (a == 0)
            st = 1;
        if (st != 0) {
            *status = st;
            return 0;
        }
        ref<auto_release_object> v(a);
        int rc = m_attached.insert(&key, &v);
        if (rc == 0)
            return a;
        if (rc == 1) {
            *status = 1;
            return 0;
        }
    }
}

void vas::sweep(rw_spin_lock::writer_lock *guard)
{
    if (m_state == 2)
        return;
    u64 n = htab_entries();
    int left = 4;
    while (m_cursor < n) {
        u64 cursor = m_cursor;
        u64 *pte = ptes() + cursor * 2;
        bool large[8];
        u64 va[8];
        for (int i = 0; i < 8; i++) {
            u64 v = pte[i * 2];
            large[i] = (v >> 2) & 1;
            int shift = 0;
            if (large[i])
                shift = lp_shift(lp_index(pte[i * 2 + 1])) - 12;
            u64 group = (cursor + i) >> 3;
            if (v & 2)
                group = ~group;
            va[i] = (v << 16 & 0xFFFFFFFFFF800000UL) | ((((group ^ (v >> 12)) << shift) << 12) & 0x7FF000);
        }
        __asm__ volatile("dcbz 0,%0" : : "r"(pte) : "memory");
        __asm__ volatile("ptesync" ::: "memory");
        for (int i = 0; i < 8; i++) {
            if (large[i])
                __asm__ volatile("tlbie %0,1" : : "r"(va[i]) : "memory");
            else
                __asm__ volatile("tlbie %0" : : "r"(va[i]) : "memory");
        }
        __asm__ volatile("eieio\n\ttlbsync\n\tptesync" ::: "memory");
        if (--left == 0) {
            guard->release_internal();
            guard->m_preemption.release();
            guard->m_held = true;
            guard->m_preemption.acquire();
            guard->acquire_internal();
            left = 4;
        }
        m_cursor = cursor + 8;
    }
}

bool vas::is_mappable()
{
    rw_spin_lock::writer_lock guard(&m_space.m_ptr->m_rw_lock);
    int r = 1;
    if (m_state != 0) {
        r = 0;
        if (m_state == 1) {
            sweep(&guard);
            r = 0;
        }
    }
    return r;
}

u64 vas::destruct()
{
    u64 rc = 0;
    if (m_owners == 0)
        return rc;
    lpar_ppe *ppe = t_context_data.m_owner;
    ppe->enter_address_space(m_space.m_ptr);
    {
        rw_spin_lock::writer_lock guard(&m_space.m_ptr->m_rw_lock);
        switch (m_state) {
        case 0:
            m_state = 1;
        case 1:
            sweep(&guard);
            if (m_state == 1) {
                unsigned char *owners = m_owners;
                m_owners = 0;
                m_state = 2;
                guard.release_internal();
                guard.m_preemption.release();
                guard.m_held = false;
                rc = 0;
                if (owners != 0)
                    free_pages(m_pool, (u64)owners,
                               64 - __builtin_clzl((1L << (m_htab_order - 4)) - 1));
                break;
            }
        case 2:
            rc = 7;
            break;
        default:
            rc = 9;
            break;
        }
    }
    t_context_data.m_owner->switch_address_space();
    return rc;
}

void vas::stopped()
{
    destruct();
}

vas::~vas()
{
    if (__builtin_expect(m_owners != 0, 1))
        free_pages(m_pool, (u64)m_owners, 64 - __builtin_clzl((1L << (m_htab_order - 4)) - 1));
}

inline void vas::invalidate_slot(u64 slot)
{
    u64 *pte = ptes() + slot * 2;
    u64 v = pte[0];
    u64 lo = pte[1];
    bool large = v & 4;
    int shift = 0;
    if (large)
        shift = lp_shift(lp_index(lo)) - 12;
    u64 group = slot >> 3;
    if (v & 2)
        group = ~group;
    u64 va = (v << 16 & 0xFFFFFFFFFF800000UL) | ((((group ^ (v >> 12)) << shift) << 12) & 0x7FF000);
    pte[0] = v & ~1UL;
    __asm__ volatile("ptesync" ::: "memory");
    if (large) {
        u64 b = ~lo & 0x7F000;
        int psz = 63 - __builtin_clzl(b & -b);
        if (m_lp_count <= psz - 12)
            return;
        __asm__ volatile("tlbie %0,1" : : "r"((va + (1L << psz) - 4096) & 0x0000FFFFFFFFF000UL) : "memory");
    } else {
        __asm__ volatile("tlbie %0" : : "r"(va & 0x0000FFFFFFFFF000UL) : "memory");
    }
    __asm__ volatile("eieio\n\ttlbsync\n\tptesync" ::: "memory");
}

u64 vas::put_entry(region_attachment *a, u64 address, int page_shift, u64 lp_bits,
                   u64 slot, u64 hi, u64 lo)
{
    if (hi & 1) {
        u64 group = slot & ~7UL;
        u64 *pte = ptes() + group * 2;
        u64 i;
        const char *what;
        for (i = group; i < group + 8; i++, pte += 2)
            if (slot != i && ((hi ^ pte[0]) & ~0x78UL) == 0) {
                what = "WARNING: PTE collision\n\texisting=";
                goto collision;
            }
        i = (((1L << (m_htab_order - 7)) - 1) << 3) ^ group;
        pte = ptes() + i * 2;
        for (int j = 0; j < 8; j++, i++, pte += 2)
            if (((hi ^ pte[0]) & ~0x78UL) == 2) {
                what = "WARNING: PTE collision(secondary)\n\texisting=";
                goto collision;
            }
        goto put;
    collision:
        console_puts(what);
        put_number(pte[0], 16, 16);
        console_puts("@");
        put_number(i, 16, 16);
        console_puts("\n\tinserted=");
        put_number(hi, 16, 16);
        console_puts("@");
        put_number(slot, 16, 16);
        console_puts("\n");
        return 4;
    }
put:
    u64 *table = ptes();
    unsigned char *owners = m_owners;
    u64 real = 0;
    if (a != 0) {
        memory_region *r = a->m_region;
        spin_lock::guard guard(&r->m_lock);
        u64 rc = r->query(t_partition, address - r->m_key, page_shift,
                                              (lo & 3) == 3, &real);
        if (rc != 0)
            return rc;
    }
    if (owners[slot] != 0 && m_state != 2)
        invalidate_slot(slot);
    owners[slot] = a->m_index;
    u64 wimg;
    if (real <= 0xFFFFFFFFUL)
        wimg = (lo & ~0x78UL) | 0x10;
    else if ((real & 0xFFFF0000000UL) == 0x28080000000UL)
        wimg = (lo & ~0x70UL) | 0x20;
    else if (real <= 0x2003FFFFFFFUL && !(real & 0x40000) && real > 0x1FFFFFFFFFFUL)
        wimg = (lo & ~0x70UL) | 0x20;
    else
        wimg = (lo & ~0x78UL) | 0x28;
    table[slot * 2 + 1] = (wimg & 0xC000000000000FFFUL) | real | lp_bits;
    __asm__ volatile("eieio" ::: "memory");
    table[slot * 2] = hi;
    __asm__ volatile("ptesync" ::: "memory");
    return 0;
}

u64 vas::insert_entry(u64 group, u64 hi, u64 lo, u64 bolted, u64 mask, u64 *index, u64 *evicted)
{
    u64 address = lo & 0x3FFFFFFFFFFFF000UL;
    int shift = 12;
    u64 lp_bits = 0;
    if (hi & 4) {
        u64 b = ~lo & 0x7F000;
        int psz = 63 - __builtin_clzl(b & -b);
        if (m_lp_count <= psz - 12)
            return HTAB_ENTRY_LOCKED;
        lp_bits = (1L << psz) - 4096;
        address -= lp_bits;
        shift = lp_shift(psz - 12);
        if (address & ((1L << shift) - 1))
            return HTAB_ENTRY_MISALIGNED;
    }
    region_attachment *a = 0;
    if (hi & 1) {
        u64 status = 0;
        a = attachment(&status, address);
        if (a == 0)
            return status;
    }
    t_context_data.m_owner->enter_address_space(m_space.m_ptr);
    u64 rc;
    {
        rw_spin_lock::writer_lock guard(&m_space.m_ptr->m_rw_lock);
        bool found = false;
        u64 slot = find_slot(group, bolted, mask, &hi, &found);
        rc = 3;
        if (found) {
            u64 *pte = ptes() + slot * 2;
            u64 old_hi = pte[0];
            u64 old_lo = pte[1];
            rc = put_entry(a, address, shift, lp_bits, slot, hi, lo);
            if (rc == 0) {
                *index = slot;
                evicted[1] = old_lo;
                evicted[0] = old_hi;
            }
        }
    }
    t_context_data.m_owner->switch_address_space();
    return rc;
}

u64 vas::write_entry(u64 index, u64 hi, u64 lo, u64 *old)
{
    u64 address = lo & 0x3FFFFFFFFFFFF000UL;
    int shift = 12;
    u64 lp_bits = 0;
    if (hi & 4) {
        u64 b = ~lo & 0x7F000;
        int psz = 63 - __builtin_clzl(b & -b);
        if (m_lp_count <= psz - 12)
            return HTAB_ENTRY_LOCKED;
        lp_bits = (1L << psz) - 4096;
        address -= lp_bits;
        shift = lp_shift(psz - 12);
        if (address & ((1L << shift) - 1))
            return HTAB_ENTRY_MISALIGNED;
    }
    region_attachment *a = 0;
    if (hi & 1) {
        u64 status = 0;
        a = attachment(&status, address);
        if (a == 0)
            return status;
    }
    t_context_data.m_owner->enter_address_space(m_space.m_ptr);
    u64 rc;
    {
        rw_spin_lock::writer_lock guard(&m_space.m_ptr->m_rw_lock);
        rc = put_entry(a, address, shift, lp_bits, index, hi, lo);
        if (rc == 0) {
            old[1] = lo;
            old[0] = hi;
        }
    }
    t_context_data.m_owner->switch_address_space();
    return rc;
}

void vas::on_region(memory_region *r)
{
    u64 key = r->m_key;
    region_attachment *a = (region_attachment *)m_attached.get(&key).m_ptr;
    if (a == 0)
        return;
    a->release();
    t_context_data.m_owner->enter_address_space(m_space.m_ptr);
    {
        rw_spin_lock::writer_lock guard(&m_space.m_ptr->m_rw_lock);
        spin_lock *l = &r->m_lock;
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        while (spin_lock::disable_and_swap(&l->m_word) != 0) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
            __asm__ volatile("mr 1,1");
            while (l->m_word != 0)
                ;
            __asm__ volatile("mr 2,2");
        }
        u64 seen = a->m_generation;
        u64 now = r->m_changes;
        if (!r->accessible(m_owner.get()) || seen < now) {
            a->m_generation = now;
            __asm__ volatile("lwsync" ::: "memory");
            l->m_word = 0;
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
            if (m_state != 2) {
                u64 n = htab_entries();
                for (u64 i = 0; i < n; i++) {
                    if (m_owners[i] == a->m_index) {
                        if (m_state != 2)
                            invalidate_slot(i);
                        m_owners[i] = 0;
                    }
                }
            }
            while (spin_lock::disable_and_swap(&l->m_word) != 0) {
                __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
                __asm__ volatile("mr 1,1");
                while (l->m_word != 0)
                    ;
                __asm__ volatile("mr 2,2");
            }
        }
        bool is_dying = r->m_dying;
        __asm__ volatile("lwsync" ::: "memory");
        l->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
        if (is_dying)
            detach(r);
    }
    t_context_data.m_owner->switch_address_space();
}
