#define MEMORY_REGION_UNIT
#include "memory_region.h"
#include "event_port.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

void memory_region::started()
{
}

void memory_region::stopped()
{
}

void lv1_query_logical_partition_address_region_info(hvcall_frame *f);

static hvcall_entry s_region_hvcalls[] = {
    { 6, lv1_query_logical_partition_address_region_info },
};

void register_region_hvcalls()
{
    register_hvcalls(1, s_region_hvcalls);
}

memory_region::memory_region(u64 *status, lpar *owner, char *class_name, u64 key, u64 size,
                             int page_shift, u64 flags)
    : typed_object((u64)"0000000"), m_owner(owner), m_class_name((u64)class_name), m_key(key), m_size(size),
      m_flags(flags), m_end(0), m_done(0), m_changes(0), m_node(0), m_page_shift(page_shift),
      m_dying(false)
{
    if (*status != 0)
        return;
    partition_callback_node *n = new (sizeof(partition_method<memory_region>))
        partition_callback_node(&owner->m_callbacks, (partition_method<memory_region> *)0, this,
                                &memory_region::on_partition);
    if (__builtin_expect(n != 0, 1))
        m_node = lf_of(n);
    else {
        m_node = 0;
        if (__builtin_expect(*status != 0, 0))
            return;
        *status = 1;
    }
}

memory_region::~memory_region()
{
    if (m_key != (u64)-1)
        segments_of(m_owner.get())->remove(m_key);
    if (__builtin_expect(m_node != 0, 0))
        m_owner->m_callbacks.remove(m_node);
}

class pending_callback_node : public auto_release_object {
public:
    u64 m_next;
    region_callback *m_callback;
};

static inline void raise_to(long *p, long v)
{
    long old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbgt- 2f\n\tstdcx. %2,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(v) : "cr0", "memory");
}

void memory_region::settle(long target)
{
    u64 *prev = &m_pending.m_head;
    for (;;) {
        u64 cur = *prev;
        if (cur & 1) {
            prev = &m_pending.m_head;
            continue;
        }
        pending_callback_node *n = (pending_callback_node *)(cur & ~1UL);
        if (n == 0)
            break;
        u64 next = n->m_next;
        if (next & 1) {
            if (lf_list::compare_and_swap(prev, (u64)n, next & ~1UL) == (u64)n)
                n->release();
            else
                prev = &m_pending.m_head;
            continue;
        }
        if (m_done >= m_end)
            break;
        n->m_callback->invoke(this);
        prev = &n->m_next;
    }
    prev = &m_listeners.m_head;
    u64 cur = *prev;
    while (cur != 0) {
        region_callback_node *n = (region_callback_node *)(cur & ~1UL);
        u64 next = n->m_next;
        if (next & 1) {
            if (lf_list::compare_and_swap(prev, cur, next & ~1UL) != cur) {
                prev = &m_listeners.m_head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next & ~1UL;
            continue;
        }
        prev = &n->m_next;
        n->callback()->invoke(this);
        cur = next;
    }
    raise_to(&m_done, target);
}

class region_lock {
public:
    spin_lock *m_lock;
    u32 m_msr;

    region_lock(spin_lock *l) : m_lock(l)
    {
        register u64 msr __asm__("r0");
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
        acquire();
    }
    void acquire()
    {
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&m_lock->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(m_lock->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    void release()
    {
        spin_lock *l = m_lock;
        u32 msr = m_msr;
        __asm__ volatile("lwsync" ::: "memory");
        l->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
    }
};

void memory_region::on_partition(lpar *p, int event)
{
    switch (event) {
    case 0:
        started();
        return;
    case 3:
        break;
    default:
        return;
    }
    region_lock lock(&m_lock);
    while (m_done < m_end) {
        lock.release();
        settle(m_end);
        lock.acquire();
    }
    lf_node *n = m_node;
    if (__builtin_expect(n == 0, 0)) {
        lock.release();
        return;
    }
    p->m_callbacks.remove(n);
    m_node = 0;
    lock.release();
    stopped();
}

static inline long query_error(int raw, u32 code)
{
    return raw == -1 ? code : ((u64)1 << (raw + 32)) | code;
}

long query_region(int raw, lpar *p, u64 address, u64 *base, u64 *size, u64 *translated,
                  u64 *page_shift, u64 *flags)
{
    if (p == 0)
        return query_error(raw - 1, 0xFFFFFFFA);
    if (__builtin_expect(address > 0x3FFFFFFFFFFFFFFFUL, 1))
        return query_error(raw, 0xFFFFFFEF);
    memory_region *r = segments_of(p)->get_containing(address, false);
    switch (__builtin_expect(r == 0, 0)) {
    case 0:
        break;
    default:
        return query_error(raw, 0xFFFFFFFA);
    }
    region_lock lock(&r->m_lock);
    while (r->m_done < r->m_end) {
        lock.release();
        r->settle(r->m_end);
        lock.acquire();
    }
    long rc;
    u64 b = r->m_key;
    if (!r->accessible(p)) {
        rc = query_error(raw, 0xFFFFFFFA);
    } else {
        *base = b;
        *size = r->m_size;
        *translated = r->rights(p, address - b);
        *page_shift = r->m_page_shift;
        rc = 0;
        *flags = r->m_flags;
    }
    lock.release();
    return rc;
}

void lv1_query_logical_partition_address_region_info(hvcall_frame *f)
{
    f->out[0] = query_region(0, t_partition, f->in[0], &f->out[1], &f->out[2],
                             &f->out[3], &f->out[4], &f->out[5]);
}

static inline void *&partition_at(linear_table_detail::table *t, u64 id)
{
    if (__builtin_expect(t->bucket_offset(t->count - 1) + t->bucket_extent(t->count - 1) - 1 < id, 0))
        return *(void **)0;
    int i = 0;
    if ((u64)1 << t->shift <= id)
        i = 64 - cntlzd(id) - t->shift;
    linear_table_detail::bucket *b = t->buckets[i].get();
    if (__builtin_expect(b == 0, 0))
        return *(void **)0;
    return *(void **)((id - t->bucket_offset(i)) * b->stride + (u64)b->slots.get());
}

long query_region_of(u64 lpar_id, u64 address, u64 *base, u64 *size, u64 *translated,
                     u64 *page_shift, u64 *flags)
{
    lpar *p = 0;
    if (g_partition_table->last_id() >= lpar_id && !g_partition_table->is_available(lpar_id))
        p = (lpar *)partition_at(g_partition_table, lpar_id);
    return query_region(1, p, address, base, size, translated, page_shift, flags);
}

long memory_region::destroy(region_guard *held)
{
    if (m_dying)
        return 7;
    m_dying = true;
    u64 end = ++m_end;
    held->release();
    settle(end);
    segments_of(m_owner.get())->clear(m_key);
    held->acquire();
    return 0;
}

long memory_region::release_by(region_guard *held)
{
    if (__builtin_expect(accessible(t_partition), 0) || t_partition->m_entry.m_id == 1)
        return destroy(held);
    return 0x997997D2B58E3C01L;
}

class vas;
template class region_method<vas>;
