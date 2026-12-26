#include "vas.h"
#include "isolated_spe.h"
#include "hvcall.h"
#include "addr_pair.h"
#include "ppe_context.h"
#include "cellos_std.h"
#include "spe_segment.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;
static second_unit s_second_unit;

static inline void lwsync()
{
    __asm__ volatile("lwsync" ::: "memory");
}
static inline void set_msr(u64 v)
{
    __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(v) : "memory");
}
static inline u64 get_msr()
{
    u64 v;
    __asm__ volatile("mfmsr %0" : "=r"(v));
    return v;
}
static inline u64 read_tb()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while ((u32)tb == 0);
    return tb;
}

static inline u32 cas(volatile u32 *p, u32 old, u32 v)
{
    u32 seen;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(seen) : "r"(p), "r"(old), "r"(v) : "cr0", "memory");
    return seen;
}

static inline void take(volatile u32 *l, u64 msr)
{
    while (cas(l, 0, 1) != 0) {
        set_msr((u16)msr);
        __asm__ volatile("mr 1,1");
        while (*l != 0)
            ;
        __asm__ volatile("mr 2,2");
        set_msr(0);
    }
    __asm__ volatile("isync" ::: "memory");
}
static inline void give(volatile u32 *l)
{
    u32 old, t;
    lwsync();
    __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(l), "r"(~1U) : "cr0", "memory");
}
static inline void give(spe_lock_guard *g)
{
    u32 old, t;
    lwsync();
    __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(g->m_lock), "r"(~1U) : "cr0", "memory");
}

class held_lock : public spe_lock_guard {
public:
    held_lock(volatile u32 *l)
    {
        m_lock = l;
        m_held = true;
        u64 msr = get_msr();
        __asm__("" : : "m"(*this));
        m_msr = msr;
        set_msr(0);
        while (cas(m_lock, 0, 1) != 0) {
            set_msr((u16)m_msr);
            __asm__ volatile("mr 1,1");
            while (*m_lock != 0)
                ;
            __asm__ volatile("mr 2,2");
            set_msr(0);
        }
        __asm__ volatile("isync" ::: "memory");
    }
    ~held_lock()
    {
        __asm__("" : "+m"(*this));
        if (m_held) {
            u32 old, t;
            lwsync();
            __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                             : "=&r"(old), "=&r"(t) : "r"(m_lock), "r"(~1U) : "cr0", "memory");
        }
        set_msr((u16)m_msr);
    }
};

static inline void tell(lf_list *l, logical_spe *s, spe_hw *hw, int event)
{
    u64 *prev = &l->m_head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        spe_switch_node *n = (spe_switch_node *)(cur & ~1UL);
        u64 next = n->m_next;
        bool marked = next & 1;
        if (__builtin_expect(marked, 0)) {
            next &= ~1UL;
            if (__builtin_expect(lf_list::compare_and_swap(prev, cur, next) != cur, 0)) {
                prev = &l->m_head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        n->callback()->invoke(s, hw, event);
        cur = next;
    }
}
static inline void tell(lf_list *l, logical_spe *s, int event)
{
    u64 *prev = &l->m_head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        spe_event_node *n = (spe_event_node *)(cur & ~1UL);
        u64 next = n->m_next;
        bool marked = next & 1;
        if (__builtin_expect(marked, 0)) {
            next &= ~1UL;
            if (__builtin_expect(lf_list::compare_and_swap(prev, cur, next) != cur, 0)) {
                prev = &l->m_head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        n->callback()->invoke(s, event);
        cur = next;
    }
}

static inline void *partition_timers()
{
    ppe_context *c = current_context();
    __asm__("" : "+r"(c));
    u64 a, b;
    ADDR_PAIR(a, b, sym_6004f0, sym_600070);
    return (char *)a + *(u64 *)((char *)c->m_owner->m_partition + 40) - b;
}

class spu_management_vpu {
public:
    u64 submit(void (*job)(spu_management_vpu *, void *), void *arg);
};

static void on_clear(u64 bits, void *arg);
static void stop_job(spu_management_vpu *v, void *arg);
static void on_timeout(void *arg);

static inline void cancel_timer(isolated_spe *s)
{
    if (s->m_timer != 0) {
        timer_list_remove(partition_timers(), s->m_timer);
        sw_timer_fini(s->m_timer);
        s->m_timer = 0;
    }
}

static inline void request_stop(isolated_spe *s, int how)
{
    cancel_timer(s);
    s->m_state |= 0x2000000000UL;
    lwsync();
    ((spu_management_vpu *)s->m_spe)->submit(stop_job, (void *)(long)how);
}

isolated_spe::~isolated_spe()
{
}

u64 isolated_spe::set_timeout(u64 ticks, u64, u64, spe_lock_guard *)
{
    if (__builtin_expect(m_state != 0x2000000000000UL, 0))
        return LV1_STATUS(1, -11);
    m_timeout = ticks;
    return 0;
}

u64 isolated_spe::load(u64 params, u64, u64, spe_lock_guard *g)
{
    u64 state = m_state;
    bool busy = __builtin_expect(state == 0x2000200000000UL || state == 0x2000300000000UL, 0);
    bool busy_copy = busy;
    if (busy_copy)
        return LV1_STATUS(1, -11);
    if (state != 0x2000000000000UL)
        return LV1_STATUS(0, -32768);
    memcpy_stub(&m_params, (void *)params, sizeof(m_params));
    switch (m_params.type) {
    case 0:
        if (__builtin_expect(get_lpar_auth_id(m_owner.get()->m_entry.m_id, &m_params.args[1]) != 0, 0))
            return LV1_STATUS(0, -16);
        if (__builtin_expect(g_iso_scheduler->enqueue(&m_node, 1) != 0, 0))
            return LV1_STATUS(0, -9);
        m_params.queue = 1;
        break;
    case 1:
    case 2:
    case 3: {
        u64 r = g_iso_scheduler->enqueue(&m_node, 0);
        if (r != 0)
            return LV1_STATUS(0, -9);
        m_params.queue = r;
        break;
    }
    }
    set_state(0x2000200000000UL, (u64)-1);
    raise(2);
    give(g);
    set_msr((u16)g->m_msr);
    g->m_held = false;
    iso_schedule(0);
    return 0;
}

inline isolated_spe::isolated_spe(lpar *l, auto_release_object *parent, int kind, u64 *status)
    : logical_spe(status, l, parent, 0x2000000000000UL, 0x2000000000000UL)
{
    m_timeout = 0;
    m_ls = 0;
    m_shadow_seg = 0;
    m_pending = 0;
    m_stop_status = 0;
    m_timer = 0;
    tell(&m_watchers, this, 0);
    m_outlet_allowed = 7;
    if (m_failed != 0)
        return;
    m_failed = 1;
    if (*status != 0)
        return;
    m_ls = spe_ls_segment_create(l, this, 0);
    m_shadow_seg = spe_shadow_segment_create(kind, l);
    if (m_ls == 0 || m_shadow_seg == 0)
        return;
    iso_shadow *sh = new (m_shadow_area) iso_shadow(m_shadow_seg->m_pages);
    m_shadow = sh;
    spe_irq_outlet *o[3];
    bool failed;
    for (int i = 0; i != 3; i++) {
        iso_class_source *src;
        if (i == 2)
            src = new (std::nothrow) iso_class_source(m_shadow, 2, 1, on_clear, this);
        else
            src = new (std::nothrow) iso_class_source(m_shadow, i, 1, 0, 0);
        if (src == 0) {
            o[i] = 0;
            failed = true;
        } else {
            u64 st = 0;
            o[i] = new (std::nothrow) spe_irq_outlet(&st, m_owner.get(), src);
            failed = o[i] == 0;
            if (st != 0) {
                o[i] = 0;
                failed = true;
            }
        }
        if (failed)
            return;
    }
    m_outlets[0] = o[0];
    m_outlets[1] = o[1];
    m_outlets[2] = o[2];
    m_failed = failed;
    m_node.init(this);
}

u64 isolated_spe_create(lpar *l, auto_release_object *parent, int kind, u64 *id,
                        u64 *ls, u64 *priv2, u64 *ps, u64 *shadow)
{
    if (g_iso_scheduler->m_spe == 0)
        return LV1_STATUS(0, -4);
    u64 status = 0;
    isolated_spe *s = new (std::nothrow) isolated_spe(l, parent, kind, &status);
    if (status != 0 || s == 0 || s->m_failed != 0)
        return LV1_STATUS(0, -2);
    segments_of(l)->set(s->m_ls->m_key, (auto_release_object *)s->m_ls);
    spe_segment_set_access(s->m_ls, 16, 0);
    segments_of(l)->set(s->m_shadow_seg->m_key, (auto_release_object *)s->m_shadow_seg);
    partition_object_publish(s->m_outlets[0]);
    partition_object_publish(s->m_outlets[1]);
    partition_object_publish(s->m_outlets[2]);
    partition_object_publish(s);
    spe_ls_segment *seg = s->m_ls;
    *id = s->m_entry.m_id;
    *ps = seg->m_key + 0x40000;
    *priv2 = seg->m_key + 0x60000;
    *ls = seg->m_key;
    *shadow = s->m_shadow_seg->m_key;
    tell(&s->m_watchers, s, 1);
    return 0;
}

void isolated_spe::stopping(spe_lock_guard *g, int)
{
    physical_spe *p = m_spe;
    switch (m_state) {
    case 0x2000200000000UL:
        g_iso_scheduler->dequeue(&m_node, (int)m_params.queue);
        break;
    case 0x2000300000000UL:
        cancel_timer(this);
        release_spe();
        break;
    }
    io_irq_outlet *o = m_outlet;
    m_outlet = 0;
    if (o != 0)
        o->release();
    set_state(0x2001000000000UL, (u64)-1);
    unlock(g);
    spe_ls_segment_destroy(m_ls);
    spe_shadow_segment *s = m_shadow_seg;
    m_ls = 0;
    spe_shadow_segment_destroy(s);
    m_shadow_seg = 0;
    if (p != 0) {
        spe_exit_isolation(&p->m_hw);
        p->reset();
        iso_schedule(1);
    }
    lock(g);
}

void isolated_spe::interrupt(u64 cls)
{
    spe_lock_guard g;
    g.m_lock = &m_lock;
    g.m_held = true;
    g.m_msr = get_msr();
    set_msr(0);
    take(g.m_lock, g.m_msr);
    if ((m_state & 0x3100000000UL) == 0x100000000UL) {
        spe_irq_source *src = m_outlets[cls]->m_source;
        spin_lock::lock l(&src->m_lock);
        u64 st = src->raised();
        if (st & 0x10000) {
            spe_segment_set_access(m_ls, 32, &m_spe->m_hw);
            spu_run(spu_id_of(&m_spe->m_hw));
        }
        if ((st & 0x20001) == 0x20001) {
            u64 pending = m_pending;
            u64 code = src->peek();
            m_stop_status = st;
            m_pending = pending | (code & 0xF);
        }
        if (st & 0x20000) {
            if (st & 0x40000)
                request_stop(this, 0);
            else
                request_stop(this, 1);
        }
        if (st & 1)
            src->fire();
    }
    if (g.m_held)
        give(&g);
    set_msr((u16)g.m_msr);
}

static void on_clear(u64 bits, void *arg)
{
    isolated_spe *s = (isolated_spe *)arg;
    u64 pending = s->m_pending;
    u64 left = pending & ~bits;
    if (pending == 0)
        return;
    s->m_pending = left;
    if (left != 0)
        return;
    if (s->m_stop_status & 0x40000)
        request_stop(s, 0);
    else
        request_stop(s, 1);
}

u64 isolated_spe::start(physical_spe *p)
{
    spe_hw *hw = &p->m_hw;
    tell(&m_watchers2, this, hw, 6);
    m_spe = p;
    m_shadow->m_hw = hw;
    p->set_context(this);
    set_state(0x2000300000000UL, (u64)-1);
    ((vas *)m_parent)->load_into(hw);
    if ((unsigned int)(m_params.type - 1) <= 2) {
        bool running = false;
        spu_is_running(spu_id_of(hw), &running);
        if (running) {
            spe_exit_isolation(hw);
            p->reset();
        }
    }
    shadow()->restore();
    m_outlets[0]->m_source->start();
    m_outlets[1]->m_source->start();
    m_outlets[2]->m_source->start();
    unsigned long id = spu_id_of(hw);
    u64 *a = m_params.args;
    int rc;
    switch (m_params.type) {
    case 0:
        rc = spu_load_appldr(id, a[0], a[1]);
        break;
    case 1:
        rc = spu_load_lv2ldr(id, a[0], a[1], a[2]);
        break;
    case 2:
        rc = spu_load_isoldr(id, a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
        break;
    case 3:
        rc = spu_load_lv1ldr(id, (const void *)a[0]);
        break;
    default:
        goto loaded;
    }
    if (rc != 0) {
        release_spe();
        p->reset();
        m_outlets[0]->m_source->stop();
        m_outlets[1]->m_source->stop();
        m_outlets[2]->m_source->stop();
        shadow()->set_error(rc);
        raise(1);
        return 6;
    }
loaded:
    u64 timeout = m_timeout;
    if (timeout != 0) {
        m_timer = m_timer_area;
        long tb = read_tb();
        long deadline = tb + (long)timeout;
        if ((long)timeout > 0) {
            if (tb > 0 && deadline <= 0)
                deadline = 0x7FFFFFFFFFFFFFFFL;
        } else if ((long)timeout < 0 && tb < 0 && deadline >= 0) {
            deadline = (long)0x8000000000000000UL;
        }
        if (m_timer != 0)
            sw_timer_init(m_timer, deadline, (void (*)())on_timeout, this);
        timer_list_add(partition_timers(), m_timer);
    }
    tell(&m_watchers2, this, hw, 7);
    raise(4);
    return 0;
}

static void stop_job(spu_management_vpu *v, void *arg)
{
    physical_spe *p = (physical_spe *)v;
    isolated_spe *s = isolated_spe::of(p->m_context);
    spe_lock_guard g;
    g.m_lock = &s->m_lock;
    g.m_held = true;
    g.m_msr = get_msr();
    set_msr(0);
    take(g.m_lock, g.m_msr);
    lwsync();
    spe_hw *hw = &p->m_hw;
    s->m_state &= ~0x2000000000UL;
    tell(&s->m_watchers2, s, hw, 4);
    s->release_spe();
    s->unlock(&g);
    spe_segment_set_access(s->m_ls, 16, 0);
    if ((int)(long)arg != 1) {
        spe_exit_isolation(hw);
        p->reset();
        s->m_outlets[0]->m_source->stop();
        s->m_outlets[1]->m_source->stop();
        s->m_outlets[2]->m_source->stop();
    }
    s->lock(&g);
    s->raise(1);
    tell(&s->m_watchers2, s, hw, 5);
    give(&g);
    set_msr((u16)g.m_msr);
    g.m_held = false;
    iso_schedule(1);
    if (g.m_held)
        give(&g);
    set_msr((u16)g.m_msr);
}

static void on_timeout(void *arg)
{
    isolated_spe *s = (isolated_spe *)arg;
    held_lock g(&s->m_lock);
    spe_hw *hw = &s->m_spe->m_hw;
    if (__builtin_expect(hw != 0, 1)) {
        tell(&s->m_watchers2, s, hw, 4);
        s->shadow()->stopped(2);
        cancel_timer(s);
        s->m_state |= 0x2000000000UL;
        lwsync();
        ((spu_management_vpu *)s->m_spe)->submit(stop_job, (void *)2);
        tell(&s->m_watchers2, s, hw, 5);
    }
}

u64 isolated_spe::stop(u64, u64, u64, spe_lock_guard *g)
{
    u64 state = m_state;
    if (state == 0x2000200000000UL) {
        g_iso_scheduler->dequeue(&m_node, (int)m_params.queue);
        set_state(0x2000000000000UL, (u64)-1);
        raise(1);
        return 0;
    }
    if (state == 0x2000300000000UL) {
        physical_spe *p = m_spe;
        spe_hw *hw = m_shadow->m_hw;
        tell(&m_watchers2, this, hw, 4);
        cancel_timer(this);
        shadow()->stopped(0);
        release_spe();
        unlock(g);
        spe_segment_set_access(m_ls, 16, 0);
        spe_exit_isolation(hw);
        p->reset();
        lock(g);
        m_outlets[0]->m_source->stop();
        m_outlets[1]->m_source->stop();
        m_outlets[2]->m_source->stop();
        raise(1);
        tell(&m_watchers2, this, hw, 5);
        give(g);
        set_msr((u16)g->m_msr);
        g->m_held = false;
        iso_schedule(1);
        return 0;
    }
    if (state == 0x2000000000000UL)
        return LV1_STATUS(1, -11);
    return LV1_STATUS(0, -32768);
}

void iso_slot::release(physical_spe *p)
{
    if (m_spe != p)
        return;
    lwsync();
    m_holder = 0;
}

bool iso_slot::try_acquire(physical_spe *p)
{
    if (m_spe != p)
        return 1;
    u64 seen;
    __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(seen) : "r"(&m_holder), "r"(0UL), "r"(-1UL) : "cr0", "memory");
    if (seen != 0)
        return 0;
    __asm__ volatile("isync" ::: "memory");
    return 1;
}

void iso_node::init(void *owner)
{
    m_owner = owner;
    m_prev = 0;
    m_next = 0;
}

void iso_queue::append(iso_node *n)
{
    iso_node *last = m_tail.m_prev;
    n->m_prev = last;
    m_tail.m_prev = n;
    last->m_next = n;
    n->m_next = &m_tail;
}

iso_node *iso_queue::pop_front()
{
    iso_node *n = m_head.m_next;
    if (n == &m_tail)
        return 0;
    m_head.m_next = n->m_next;
    iso_node *next = n->m_next;
    n->m_next = 0;
    next->m_prev = &m_head;
    n->m_prev = 0;
    return n;
}

iso_node *iso_queue::front()
{
    iso_node *n = m_head.m_next;
    return n == &m_tail ? 0 : n;
}

u64 iso_queue::remove(iso_node *n)
{
    iso_node *prev = n->m_prev;
    if (prev == 0)
        return 3;
    iso_node *next = n->m_next;
    prev->m_next = next;
    n->m_next = 0;
    next->m_prev = prev;
    n->m_prev = 0;
    return 0;
}
