#include "vas.h"
#include "isolated_spe.h"
#include "hvcall.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "spe_segment.h"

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
static inline void give(spe_lock_guard *g)
{
    u32 old, t;
    lwsync();
    __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(g->m_lock), "r"(~1U) : "cr0", "memory");
}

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

void iso_spe::interrupt(u64 cls)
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
        u32 st = src->raised();
        if (st & 0x10000) {
            spe_segment_set_access(m_ls, 32, &m_spe->m_hw);
            set_state(0x3000300000001UL, 7);
            raise(16);
        }
        if ((st & 0x20000) && m_state != 0x3000300000003UL) {
            set_state(0x3000300000003UL, 11);
            raise(8);
        }
        if (st & 1)
            src->fire();
    }
    if (g.m_held)
        give(&g);
    set_msr((u16)g.m_msr);
}

u64 iso_spe::resume(u64, u64, u64, spe_lock_guard *)
{
    if (__builtin_expect(m_state != 0x3000300000001UL, 0))
        return LV1_STATUS(1, -11);
    spu_run(spu_id_of(&m_spe->m_hw));
    set_state(0x3000300000002UL, (u64)-1);
    raise(4);
    return 0;
}

void iso_spe::stopping(spe_lock_guard *g, int)
{
    physical_spe *p = m_spe;
    if (p != 0)
        release_spe();
    io_irq_outlet *o = m_outlet;
    m_outlet = 0;
    if (o != 0)
        o->release();
    set_state(0x3001000000000UL, (u64)-1);
    unlock(g);
    spe_ls_segment_destroy(m_ls);
    spe_shadow_segment *s = m_shadow_seg;
    m_ls = 0;
    spe_shadow_segment_destroy(s);
    m_shadow_seg = 0;
    if (p != 0) {
        spe_exit_isolation(&p->m_hw);
        p->reset();
    }
    lock(g);
    release_physical();
}

inline iso_spe::iso_spe(lpar *l, auto_release_object *parent, int kind, u64 *status)
    : raw_spe(l, parent, 0x3000000000000UL, 0x3000000000000UL, status)
{
    m_shadow_seg = 0;
    m_ls = 0;
    tell(&m_watchers, this, 0);
    m_outlet_allowed = 31;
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
        iso_class_source *src = new (std::nothrow) iso_class_source(m_shadow, i, 0, 0, 0);
        if (src == 0) {
            o[i] = 0;
            failed = true;
        } else {
            u64 st = 0;
            o[i] = new (std::nothrow) spe_irq_outlet(&st, m_owner.get(), (spe_irq_source *)src);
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
}

u64 iso_spe_create(lpar *l, auto_release_object *parent, int kind, u64 *id,
                   u64 *ls, u64 *priv2, u64 *ps, u64 *shadow)
{
    u64 status = 0;
    iso_spe *s = new (std::nothrow) iso_spe(l, parent, kind, &status);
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

u64 iso_spe::stop(u64, u64, u64, spe_lock_guard *g)
{
    physical_spe *p = m_spe;
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(p == 0, 0))
        return LV1_STATUS(1, -11);
    tell(&m_watchers2, this, hw, 4);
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
    release_physical();
    tell(&m_watchers2, this, hw, 5);
    return 0;
}

void iso_spe::started()
{
    spe_hw *hw = &m_spe->m_hw;
    tell(&m_watchers2, this, hw, 6);
    ((vas *)m_parent)->load_into(hw);
    shadow()->restore();
    m_outlets[0]->m_source->start();
    m_outlets[1]->m_source->start();
    m_outlets[2]->m_source->start();
    int rc = spu_load_isoldr(spu_id_of(hw), m_args.a0, m_args.auth_id, m_args.a[0],
                             m_args.a[1], m_args.a[2], m_args.a[3], m_args.a[4]);
    if (rc != 0) {
        physical_spe *p = m_spe;
        release_spe();
        p->reset();
        m_outlets[0]->m_source->stop();
        m_outlets[1]->m_source->stop();
        m_outlets[2]->m_source->stop();
        shadow()->set_error(rc);
        raise(1);
        return;
    }
    set_state(0x3000300000000UL, 2);
    tell(&m_watchers2, this, hw, 7);
}

u64 iso_spe::start(u64 args, u64 index, u64, spe_lock_guard *)
{
    if (__builtin_expect(m_state != 0x3000000000000UL, 0))
        return LV1_STATUS(1, -11);
    m_args = *(iso_spe_args *)args;
    if (__builtin_expect(get_lpar_auth_id(m_owner.get()->m_entry.m_id, &m_args.auth_id) != 0, 0))
        return LV1_STATUS(0, -16);
    switch (bind(index)) {
    case 0:
        set_state(0x3000200000000UL, (u64)-1);
        raise(2);
        iso_spe::started();
        return 0;
    case 2:
    case 4:
        return LV1_STATUS(0x80, -9);
    case 6:
        return LV1_STATUS(0x80, -6);
    }
    return LV1_STATUS(1, -11);
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
