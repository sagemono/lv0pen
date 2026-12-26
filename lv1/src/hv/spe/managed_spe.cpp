#include "vas.h"
#include "logical_spe.h"
#include "hvcall.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "spe_segment.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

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

static inline u32 cas(volatile u32 *p, u32 old, u32 v)
{
    u32 seen;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(seen) : "r"(p), "r"(old), "r"(v) : "cr0", "memory");
    return seen;
}
static inline void give(volatile u32 *l)
{
    u32 old, t;
    lwsync();
    __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(l), "r"(~1U) : "cr0", "memory");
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

class loaded_spe : public raw_spe {
public:
    char m_shadow_area[sizeof(spe_shadow)];
    spe_ls_segment *m_ls;
    spe_shadow_segment *m_shadow_seg;

    loaded_spe(lpar *l, auto_release_object *parent, u64 state, u64 *status)
        : raw_spe(l, parent, state, state, status)
    {
        m_shadow_seg = 0;
        m_ls = 0;
    }

    void stopping(spe_lock_guard *g, int event);
    void interrupt(u64 cls);
};

void loaded_spe::stopping(spe_lock_guard *g, int)
{
    physical_spe *p = m_spe;
    if (p != 0)
        release_spe();
    set_state(0x1001000000000UL, (u64)-1);
    io_irq_outlet *o = m_outlet;
    m_outlet = 0;
    if (o != 0)
        o->release();
    unlock(g);
    spe_ls_segment_destroy(m_ls);
    spe_shadow_segment *s = m_shadow_seg;
    m_ls = 0;
    spe_shadow_segment_destroy(s);
    m_shadow_seg = 0;
    if (p != 0)
        p->reset();
    lock(g);
    release_physical();
}

void loaded_spe::interrupt(u64 cls)
{
    held_lock g(&m_lock);
    if (__builtin_expect((m_state & 0x3100000000UL) == 0x100000000UL, 1)) {
        spe_irq_source *s = m_outlets[cls]->m_source;
        spin_lock::lock sg(&s->m_lock);
        if (__builtin_expect((s->raised() & 1) != 0, 1))
            s->fire();
    }
}

class managed_spe : public loaded_spe {
public:
    managed_spe(lpar *l, auto_release_object *parent, int kind, u64 *status)
        : loaded_spe(l, parent, 0x1000000000000UL, status)
    {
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
        spe_shadow *sh = new (m_shadow_area) spe_shadow(m_shadow_seg->m_pages);
        m_shadow = sh;
        spe_irq_outlet *o[3];
        for (int i = 0; i != 3; i++) {
            spe_irq_source *src = new (std::nothrow) spe_class_source(m_shadow, i);
            bool failed;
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
        m_failed = 0;
    }

    u64 run(u64 index, u64, u64, spe_lock_guard *);
    void started();
    u64 stop(u64, u64, u64, spe_lock_guard *g);
};

u64 managed_spe_create(lpar *l, auto_release_object *parent, int kind, u64 *id,
                       u64 *ls, u64 *priv2, u64 *ps, u64 *shadow)
{
    u64 status = 0;
    managed_spe *s = new (std::nothrow) managed_spe(l, parent, kind, &status);
    if (status != 0 || s == 0 || s->m_failed != 0)
        return LV1_STATUS(0, -2);
    *id = s->m_entry.m_id;
    segments_of(l)->set(s->m_ls->m_key, (auto_release_object *)s->m_ls);
    segments_of(l)->set(s->m_shadow_seg->m_key, (auto_release_object *)s->m_shadow_seg);
    partition_object_publish(s->m_outlets[0]);
    partition_object_publish(s->m_outlets[1]);
    partition_object_publish(s->m_outlets[2]);
    partition_object_publish(s);
    spe_ls_segment *seg = s->m_ls;
    *ps = seg->m_key + 0x40000;
    *priv2 = seg->m_key + 0x60000;
    *ls = seg->m_key;
    *shadow = s->m_shadow_seg->m_key;
    tell(&s->m_watchers, s, 1);
    return 0;
}

void managed_spe::started()
{
    spe_hw *hw = &m_spe->m_hw;
    tell(&m_watchers2, this, hw, 6);
    ((vas *)m_parent)->load_into(hw);
    m_shadow->restore();
    m_outlets[0]->m_source->start();
    m_outlets[1]->m_source->start();
    m_outlets[2]->m_source->start();
    spe_segment_set_access(m_ls, 32, hw);
    set_state(0x1000300000000UL, (u64)-1);
    tell(&m_watchers2, this, hw, 7);
    raise(4);
}

u64 managed_spe::run(u64 index, u64, u64, spe_lock_guard *)
{
    switch (m_state) {
    case 0x1000200000000UL:
    case 0x1000300000000UL:
        return LV1_STATUS(1, -11);
    case 0x1000000000000UL:
        switch (bind(index)) {
        case 0:
            set_state(0x1000200000000UL, (u64)-1);
            raise(2);
            managed_spe::started();
            return 0;
        case 2:
        case 4:
            return LV1_STATUS(2, -9);
        case 6:
            return LV1_STATUS(2, -6);
        }
    }
    return LV1_STATUS(0, -32768);
}

u64 managed_spe::stop(u64, u64, u64, spe_lock_guard *g)
{
    physical_spe *p = m_spe;
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(p == 0, 0))
        return LV1_STATUS(1, -11);
    tell(&m_watchers2, this, hw, 4);
    release_spe();
    unlock(g);
    spe_segment_set_access(m_ls, 16, 0);
    p->reset();
    lock(g);
    m_outlets[0]->m_source->stop();
    m_outlets[1]->m_source->stop();
    m_outlets[2]->m_source->stop();
    raise(1);
    release_physical();
    tell(&m_watchers2, this, hw, 5);
    return 0;
}
