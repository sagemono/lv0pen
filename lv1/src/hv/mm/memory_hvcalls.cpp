#define MEMORY_SEGMENT_UNIT
#define LINEAR_TABLE_FIND
#include "memory_segment.h"
#include "event_port.h"
#include "io_irq.h"
#include "cellos_std.h"
#include "addr_pair.h"
#include "heap.h"
#include "thread_memory.h"
#include "unit_static.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define LV1_ILLEGAL_PARAMETER   (-17)
#define LV1_DENIED_BY_POLICY    (-8)
#define LV1_BUSY                (-9)

#define SEGMENT_GOING           0x997997D2B58E3C01UL
#define SEGMENT_NO_SPACE        0x62F67B35EFA59C03UL

static inline u64 arg_status(int arg, int code)
{
    if (arg == 0)
        return (u32)code;
    return (1UL << (arg + 31)) | (u32)code;
}

bool memory_segment::accessible(lpar *p)
{
    if (m_dying)
        return false;
    return p == m_lpar;
}

void memory_segment::add_user()
{
    m_users++;
}

void memory_segment::remove_user()
{
    m_users--;
}

u32 memory_segment::rights(lpar *p, u64)
{
    return accessible(p) ? 3 : 0;
}

void lv1_allocate_memory(hvcall_frame *f);
void lv1_release_memory(hvcall_frame *f);

static hvcall_entry s_memory_hvcalls[2] = {
    { 0, lv1_allocate_memory },
    { 13, lv1_release_memory },
};

void register_memory_hvcalls()
{
    register_hvcalls(2, s_memory_hvcalls);
}

u64 memory_segment::query(lpar *p, u64 address, int access, bool, u64 *real)
{
    list_link unused;
    unused.next = &unused;
    unused.prev = &unused;
    if (__builtin_expect(!accessible(p), 0))
        return SEGMENT_GOING;
    if (__builtin_expect(m_page_shift < access, 0))
        return SEGMENT_GOING + 1;
    page_store *s = m_store;
    *real = (u64)s->m_pages.get()[address >> s->m_shift] + (address & ((1UL << s->m_shift) - 1));
    return 0;
}

page_store::~page_store()
{
    if (m_pages.get() != 0) {
        long n = m_size >> m_shift;
        for (long i = 0; i < n; i++) {
            void *page = m_pages.get()[i];
            bool used = page != 0;
            bool used_copy = used;
            if (used_copy)
                free_pages(m_pool, (u64)page, m_shift);
        }
        std::free(m_pages.get());
    }
}

u64 memory_segment::real_address(lpar *p, u64 address, u64 *real)
{
    if (__builtin_expect(!accessible(p), 0))
        return SEGMENT_GOING;
    page_store *s = m_store;
    *real = (u64)s->m_pages.get()[address >> s->m_shift] + (address & ((1UL << s->m_shift) - 1));
    return 0;
}

memory_segment::~memory_segment()
{
    lpar *p = m_lpar;
    if (__builtin_expect(p != 0, 1) && __builtin_expect(m_node != 0, 1))
        p->m_callbacks.remove(m_node);
}

u64 memory_segment::unmap()
{
    region_guard g(this);
    while (m_done < m_end) {
        g.release();
        settle(m_end);
        g.acquire();
    }
    if (m_users > 0)
        return 2;
    u64 r = release_by(&g);
    drop();
    return r;
}

static u64 release_memory(int arg, lpar *p, u64 address)
{
    if (p == 0)
        return arg_status(arg, LV1_NO_ENTRY);
    if (address > 0x3FFFFFFFFFFFFFFFUL)
        return arg_status(arg + 1, LV1_ILLEGAL_PARAMETER);
    memory_region *s = (memory_region *)segments_of(p)->get(address, false);
    if (s == 0)
        return arg_status(arg + 1, LV1_NO_ENTRY);
    if (__builtin_expect(s->m_class_name != g_memory_segment_kind, 1))
        return arg_status(arg + 1, LV1_DENIED_BY_POLICY);
    switch (((memory_segment *)s)->unmap()) {
    case 0:
        return 0;
    case 2:
        return arg_status(arg + 1, LV1_BUSY);
    case 7:
    case SEGMENT_GOING:
        return arg_status(arg + 1, LV1_NO_ENTRY);
    default:
        return (u32)LV1_INTERNAL_ERROR;
    }
}

void lv1_release_memory(hvcall_frame *f)
{
    f->out[0] = release_memory(0, t_partition, f->in[0]);
}

static inline lpar *find_partition(u64 id)
{
    lpar *p = 0;
    if (id <= g_partition_table->last_id() && !g_partition_table->is_available(id))
        p = (lpar *)g_partition_table->find(id);
    return p;
}

u64 release_partition_memory(u64 lpar, u64 address)
{
    return release_memory(1, find_partition(lpar), address);
}

memory_segment::memory_segment(u64 *status, lpar *p, page_store *store, u64 size,
                               int shift, u64 flags)
    : memory_region(status, p, g_memory_segment_kind,
              segments_of(p)->allocate(status, size, shift, flags & 1, (flags & 8) != 0),
              size, shift, flags),
      m_node(0), m_store(store), m_lpar(p)
{
    m_users = 0;
    partition_callback_node *n = new (sizeof(partition_method<memory_segment>))
        partition_callback_node(&p->m_callbacks, (partition_method<memory_segment> *)0,
                                this, &memory_segment::on_partition_event);
    if (__builtin_expect(n != 0, 1))
        m_node = n;
    else {
        m_node = 0;
        if (__builtin_expect(*status != 0, 0))
            return;
        *status = 1;
    }
}

void memory_segment::on_partition_event(lpar *p, int event)
{
    region_guard g(this);
    while (m_done < m_end) {
        g.release();
        settle(m_end);
        g.acquire();
    }
    if (m_lpar != p || event != 3)
        return;
    destroy(&g);
    drop();
}

static u64 allocate_memory(int arg, lpar *p, u64 size, u64 shift, u64 kind, u64 flags,
                           u64 *address, u64 *count)
{
    if (p == 0)
        return arg_status(arg, LV1_NO_ENTRY);
    if (size > 0x3FFFFFFFFFFFFFFFUL)
        return arg_status(arg + 1, LV1_ILLEGAL_PARAMETER);
    if (shift - 12 > 49)
        return arg_status(arg + 2, LV1_ILLEGAL_PARAMETER);
    int s = shift;
    u64 page = 1UL << shift;
    if ((size & (page - 1)) != 0)
        return arg_status(arg + 1, LV1_ILLEGAL_PARAMETER) | arg_status(arg + 2, 0);
    if (kind > 1)
        return arg_status(arg + 3, LV1_NO_ENTRY);
    if ((flags & 0xF) != flags)
        return arg_status(arg + 4, LV1_ILLEGAL_PARAMETER);
    stockpile *pool;
    if (p->m_system)
        pool = t_page_pool;
    else {
        unsigned int pir;
        __asm__ volatile("mfspr %0,1023" : "=r"(pir));
        pool = thread_memory_for(p->m_entry.m_id)->page_pool(pir);
    }
    u64 status = 0;
    page_store *store = new (std::nothrow) page_store(&status, size, s, pool);
    if (store == 0 || status != 0)
        return (u32)LV1_RESOURCE_SHORTAGE;
    u64 off;
    for (off = 0; off < size; off += page) {
        void *pg = allocate_pages(pool, s);
        if (pg == 0)
            break;
        store->m_pages.get()[off >> store->m_shift] = pg;
    }
    if (off < size) {
        while (off >= page && off != page) {
            off -= page;
            free_pages(pool, (u64)store->m_pages.get()[off >> store->m_shift], s);
            store->m_pages.get()[off >> store->m_shift] = 0;
        }
        return (u32)LV1_RESOURCE_SHORTAGE;
    }
    memory_segment *m = new (std::nothrow) memory_segment(&status, p, store, size, s, flags);
    if (m != 0 && status == 0) {
        u64 a = m->m_key;
        segments_of(p)->set(a, m);
        *address = a;
        *count = 1;
        return 0;
    }
    if (status == SEGMENT_NO_SPACE)
        return arg_status(arg + 4, LV1_DUPLICATE_ENTRY);
    return (u32)LV1_RESOURCE_SHORTAGE;
}

u64 allocate_partition_memory(u64 lpar, u64 size, u64 shift, u64 kind, u64 flags,
                              u64 *address, u64 *count)
{
    return allocate_memory(1, find_partition(lpar), size, shift, kind, flags, address, count);
}

void lv1_allocate_memory(hvcall_frame *f)
{
    f->out[0] = allocate_memory(0, t_partition, f->in[0], f->in[1], f->in[2], f->in[3],
                                &f->out[1], &f->out[2]);
}
