#define LPM_MONITOR_REF_DTOR
#define LPM_TRACE_UNIT
#include "lpm.h"
#include "lpm_trace.h"
#include "lpm_watch.h"
#include "lpar.h"
#include "io_irq.h"
#include "memory_region.h"
#include "memory_segment.h"
#include "cellos_std.h"
#include "net_segment_lock.h"
#include "unit_counter.h"

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

static inline lf_list *lpm_callbacks(lpm *o)
{
    return (lf_list *)((char *)o + 0x6c8);
}

static inline bool alive(auto_release_object *o)
{
    return o != 0 && (o->m_count >> 2) != 0;
}

template <class G> static inline void settle_locked(memory_segment *s, G &g)
{
    while (s->m_done < s->m_end) {
        g.release();
        s->settle(s->m_end);
        g.acquire();
    }
}

static inline void atomic_add(u32 *p, long v)
{
    u32 old, t;
    __asm__ volatile("1: lwarx %0,0,%2\n\tadd %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(p), "r"(v) : "cr0", "memory");
}
static inline void wait_idle(lpm_trace *t)
{
    while (__builtin_expect(lpm_cas32(&t->m_users, 0, 0) != 0, 0)) {
        __asm__ volatile("mr 1,1");
        while (__builtin_expect((int)t->m_users != 0, 0))
            ;
        __asm__ volatile("mr 2,2");
    }
}

struct lpm_spider_ddr_ok {
    char pad0[0x28];
    bool m_ok;
};

static inline lpm_trace_store *store_of(lpm_trace_buffer *b)
{
    return (lpm_trace_store *)b;
}

long lpm_trace::do_copy_out(u64 offset, u64 size, u64 *copied)
{
    lpm_trace_store *b = store_of(m_buffer);
    if (__builtin_expect(b == 0, 0)) {
        *copied = 0;
        return 0;
    }
    spin_lock::lock g(&m_lock);
    return b->copy_out(offset, size, copied);
}

long lpm_trace::copy_out(u64 offset, u64 size, u64 *copied)
{
    long rc = 0;
    if (__builtin_expect(m_closed == 1, 0)) {
        *copied = 0;
        return rc;
    }
    atomic_add(&m_users, 1);
    rc = do_copy_out(offset, size, copied);
    atomic_add(&m_users, -1);
    return rc;
}

void lpm_trace::stop_buffer()
{
    lpm_trace_store *b = store_of(m_buffer);
    if (__builtin_expect(b != 0, 1))
        b->stop();
}

void lpm_trace::start_buffer()
{
    lpm_trace_store *b = store_of(m_buffer);
    if (__builtin_expect(b != 0, 1))
        b->start();
}

u64 lpm_trace::map(lpm_trace_map *req, u64 *out)
{
    u64 rc = 0;
    if (__builtin_expect(m_closed == 1, 0)) {
        *out = 0;
        return rc;
    }
    atomic_add(&m_users, 1);
    rc = do_map(req, out);
    atomic_add(&m_users, -1);
    return rc;
}

inline lpm_segment_ref::~lpm_segment_ref()
{
    if (m_ptr != 0)
        ((auto_release_object *)m_ptr)->release();
}

inline void lpm_segment_ref::reset()
{
    memory_segment *old = m_ptr;
    m_ptr = 0;
    if (old != 0)
        ((auto_release_object *)old)->release();
}

inline lpm_trace::~lpm_trace()
{
}

lpm_trace::lpm_trace(u64 *status, lpm *o, lpm_trace_setup *s)
{
    m_users = 0;
    m_lock.m_word = 0;
    m_closed = 0;
    m_segment.m_ptr = 0;
    m_buffer = 0;
    m_owner.owner = o;
    if (o != 0)
        o->attach(&m_owner);
    u64 addr = s->m_addr;
    m_node = 0;
    if ((addr & 0xf) != 0) {
        *status = LPM_MAP_TAG | 4;
        return;
    }
    u64 len = s->m_limit;
    if ((len & 0xf) != 0) {
        *status = LPM_MAP_TAG | 5;
        return;
    }
    lpar *p = o->m_owner.get();
    memory_segment *seg;
    u64 off;
    if (len <= 0xf || addr > 0x3fffffffffffffffUL
        || (seg = (memory_segment *)segments_of(p)->get_containing(addr, false)) == 0
        || seg->m_class_name != g_memory_segment_kind
        || seg->m_size - (off = addr - seg->m_key) < s->m_limit) {
        *status = LPM_MAP_TAG | 2;
        return;
    }
    {
        spin_lock::lock g(&seg->m_lock);
        settle_locked(seg, g);
        u64 real;
        if (!seg->accessible(o->m_owner.get())
            || (real = 0, seg->real_address(o->m_owner.get(), off, &real) != 0)) {
            *status = LPM_MAP_TAG | 2;
            return;
        }
    }
    lpm *self = alive(m_owner.owner) ? (lpm *)m_owner.owner : 0;
    lpm_callback_node *n = new (sizeof(member_lpm_callback<lpm_trace>))
        lpm_callback_node(lpm_callbacks(self), (member_lpm_callback<lpm_trace> *)0,
                          this, &lpm_trace::on_event);
    if (n == 0) {
        m_node = 0;
        *status = 1;
        return;
    }
    m_node = lf_of(n);
    ((auto_release_object *)seg)->add_ref();
    memory_segment *old = swap_pointer(&m_segment.m_ptr, seg);
    if (old != 0)
        ((auto_release_object *)old)->release();
    {
        spin_lock::lock g(&m_segment.m_ptr->m_lock);
        settle_locked(m_segment.m_ptr, g);
        m_segment.m_ptr->add_user();
    }
    s->m_mem = seg;
    *status = 0;
}

class lpm_ring_trace : public lpm_trace {
public:
    lpm_trace_internal m_store;

    lpm_ring_trace(u64 *status, lpm *o, lpm_trace_setup *s);
};

class lpm_ddr_trace : public lpm_trace {
public:
    lpm_trace_ddr m_store;

    lpm_ddr_trace(u64 *status, lpm *o, lpm_trace_setup *s);
};

lpm_ddr_trace::lpm_ddr_trace(u64 *status, lpm *o, lpm_trace_setup *s)
    : lpm_trace(status, o, s), m_store(s, &o->m_regs)
{
    lpm_privileges p;
    p.m_count = 0;
    p.m_mask = 0;
    p.m_p0 = false;
    p.m_p1 = false;
    p.m_p2 = false;
    p.m_p3 = false;
    p.m_p4 = false;
    p.m_p5 = false;
    p.m_p6 = false;
    p.m_p7 = false;
    p.m_p8 = false;
    p.m_p9 = false;
    p.m_p10 = false;
    lpm_get_privileges(o->m_node_id, &p);
    if (__builtin_expect(!p.m_p2, 0)) {
        *status = 0xb641446d735d8401UL;
        return;
    }
    if (__builtin_expect(*status == 0, 1)) {
        m_store.init();
        m_buffer = (lpm_trace_buffer *)&m_store;
    }
}

lpm_ring_trace::lpm_ring_trace(u64 *status, lpm *o, lpm_trace_setup *s)
    : lpm_trace(status, o, s), m_store(s, &o->m_regs)
{
    lpm_privileges p;
    p.m_count = 0;
    p.m_mask = 0;
    p.m_p0 = false;
    p.m_p1 = false;
    p.m_p2 = false;
    p.m_p3 = false;
    p.m_p4 = false;
    p.m_p5 = false;
    p.m_p6 = false;
    p.m_p7 = false;
    p.m_p8 = false;
    p.m_p9 = false;
    p.m_p10 = false;
    lpm_get_privileges(o->m_node_id, &p);
    if (__builtin_expect(!p.m_p1, 0))
        *status = 0xb641446d735d8401UL;
    if (__builtin_expect(*status == 0, 1)) {
        m_store.init();
        m_buffer = (lpm_trace_buffer *)&m_store;
    }
}

u64 lpm_trace::do_map(lpm_trace_map *req, u64 *out)
{
    if (m_buffer == 0) {
        *out = 0;
        return 0;
    }
    u64 addr = req->m_c;
    u64 len = req->m_a;
    if (addr > 0x3fffffffffffffffUL)
        return LPM_MAP_TAG | 7;
    lpm *self = alive(m_owner.owner) ? (lpm *)m_owner.owner : 0;
    memory_segment *seg = (memory_segment *)segments_of(self->m_owner.get())->get_containing(addr, false);
    u64 off;
    if (seg == 0 || seg->m_class_name != g_memory_segment_kind
        || seg->m_size - (off = addr - seg->m_key) < len)
        return LPM_MAP_TAG | 7;
    {
        spin_lock::lock g(&seg->m_lock);
        settle_locked(seg, g);
        lpm *a = alive(m_owner.owner) ? (lpm *)m_owner.owner : 0;
        if (!seg->accessible(a->m_owner.get()))
            return LPM_MAP_TAG | 7;
        lpm *b = alive(m_owner.owner) ? (lpm *)m_owner.owner : 0;
        u64 real = 0;
        if (seg->real_address(b->m_owner.get(), off, &real) != 0)
            return LPM_MAP_TAG | 7;
    }
    req->m_d = (u64)seg;
    spin_lock::lock g(&m_lock);
    return store_of(m_buffer)->map(req, out);
}

void lpm_trace::close()
{
    if (__builtin_expect(spin_lock::swap((volatile u32 *)&m_closed, 1) == 1, 0))
        return;
    wait_idle(this);
    if (__builtin_expect(m_node != 0, 1)) {
        auto_release_object *o = m_owner.owner;
        if (__builtin_expect(o != 0, 1) && __builtin_expect((o->m_count >> 2) != 0, 0)) {
            lpm_callbacks((lpm *)o)->remove(m_node);
            m_node = 0;
        }
    }
    lpm_trace_store *b = store_of(m_buffer);
    if (__builtin_expect(b != 0, 1))
        b->stop();
    if (__builtin_expect(m_owner.owner != 0, 1))
        m_owner.owner->detach(&m_owner);
    memory_segment *seg = m_segment.m_ptr;
    if (__builtin_expect(seg != 0, 0)) {
        segment_lock g(&seg->m_lock);
        settle_locked(seg, g);
        m_segment->remove_user();
    }
    m_segment.reset();
    closed();
}

void lpm_trace::on_event(void *, int event)
{
    if (__builtin_expect(m_closed == 1, 0))
        return;
    switch (event) {
    case 1:
        stop_buffer();
        break;
    case 2:
        close();
        break;
    case 0:
        wait_idle(this);
        start_buffer();
        break;
    }
}

lpm_trace *lpm_make_trace(u64 *status, lpm *o, lpm_trace_config *c)
{
    lpm_trace_setup *s = (lpm_trace_setup *)c;
    u32 mode = s->m_type;
    if (mode == 0) {
        *status = 0;
        return 0;
    }
    if (mode > 2) {
        *status = LPM_MAP_TAG | 1;
        return 0;
    }
    lpm_trace *t;
    if (mode == 1) {
        t = new (std::nothrow) lpm_ring_trace(status, o, s);
    } else {
        if (!((lpm_spider_ddr_ok *)g_spider_ddr)->m_ok) {
            *status = 0xb641446d735d8401UL;
            return 0;
        }
        t = new (std::nothrow) lpm_ddr_trace(status, o, s);
    }
    if (t != 0 && *status != 0)
        t->close();
    return t;
}

spin_lock g_lpm_trace_lock;
static iosys_unit s_iosys_unit;
