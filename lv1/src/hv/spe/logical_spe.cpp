#define LOGICAL_SPE_UNIT
#include "logical_spe.h"
#include "hvcall.h"
#include "isolated_spe.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define REG64(base, off)    (*(volatile u64 *)((char *)(base) + (off)))
#define REG32(base, off)    (*(volatile u32 *)((char *)(base) + (off)))

static inline void eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}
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
static inline void spe_delay()
{
    for (int i = 10; i != 0; i--)
        __asm__ volatile("nop");
}

static inline u32 cas(volatile u32 *p, u32 old, u32 v)
{
    u32 seen;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(seen) : "r"(p), "r"(old), "r"(v) : "cr0", "memory");
    return seen;
}
static inline void take(spe_lock_guard *g)
{
    while (cas(g->m_lock, 0, 1) != 0) {
        set_msr((u16)g->m_msr);
        __asm__ volatile("mr 1,1");
        while (*g->m_lock != 0)
            ;
        __asm__ volatile("mr 2,2");
        set_msr(0);
    }
    __asm__ volatile("isync" ::: "memory");
}
static inline void give(spe_lock_guard *g)
{
    lwsync();
    u32 old, t;
    __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(g->m_lock), "r"(~1U) : "cr0", "memory");
}

void logical_spe::raise(u64 why)
{
    io_irq_outlet *o = m_outlet;
    if (o != 0 && (why & m_outlet_mask) != 0)
        io_irq_outlet_raise(o);
}

u64 logical_spe::call_locked(spe_method m, u64 a, u64 b, u64 c)
{
    spe_lock_guard g;
    g.m_lock = &m_lock;
    g.m_held = true;
    g.m_msr = get_msr();
    set_msr(0);
    take(&g);
    u64 r;
    for (;;) {
        if (__builtin_expect((m_state & 0x7000000000UL) == 0, 1)) {
            r = (this->*m)(a, b, c, &g);
            break;
        }
        if (__builtin_expect((m_state & 0x1000000000UL) != 0, 0)) {
            r = LV1_STATUS(1, -6);
            break;
        }
        __asm__ volatile("mr 1,1");
        give(&g);
        set_msr((u16)g.m_msr);
        g.m_held = false;
        while ((m_state & 0x2000000000UL) != 0)
            spe_delay();
        g.m_held = true;
        set_msr(0);
        take(&g);
        __asm__ volatile("mr 2,2");
    }
    if (g.m_held)
        give(&g);
    set_msr((u16)g.m_msr);
    return r;
}

void logical_spe::shutdown()
{
    if (__builtin_expect(m_failed == 0, 1))
        call_locked(&logical_spe::destroy, 0, 0, 0);
}

void spe_lpar_event(lpar_context *c, int event)
{
    if (event == 5)
        suspend_partition_spes(c->m_lpar);
}

#define PRIV1_KEY(reg)  ((reg) ^ 0x8000000000000000UL)
static inline u64 merge_priv1(spe_shadow *s, u64 key, u64 value, bool running)
{
    u64 v;
    switch (key) {
    case PRIV1_KEY(0):
        v = (value & 9) | (s->m_sr1 & ~9UL);
        s->m_sr1 = v;
        if (running)
            REG64(s->m_hw->m_priv1, 0) = v;
        break;
    case PRIV1_KEY(0x600):
        v = (value & 0x1b) | (s->m_class0_mask & ~0x1bUL);
        s->m_class0_mask = v;
        if (running)
            REG64(s->m_hw->m_priv1, 0x600) = v;
        break;
    case PRIV1_KEY(0x710):
        v = (value | s->m_fir) & 0xFFFF;
        s->m_fir = v;
        if (running)
            REG64(s->m_hw->m_priv1, 0x710) = v;
        break;
    case PRIV1_KEY(0x808):
        v = (value & 0x3FFFF0003FFFFUL) | (s->m_tlb_index_hint & ~0x3FFFF0003FFFFUL);
        s->m_tlb_index_hint = v;
        if (running)
            REG64(s->m_hw->m_priv1, 0x808) = v;
        break;
    case PRIV1_KEY(0x820):
        v = (value & 0x1F1F1FE1UL) | (s->m_resource_id & ~0x1F1F1FE1UL);
        s->m_resource_id = v;
        if (running)
            REG64(s->m_hw->m_priv1, 0x820) = v;
        break;
    default:
        return LV1_STATUS(2, -17);
    }
    return 0;
}

u64 logical_spe::set_priv1(u64 reg, u64 value, u64, spe_lock_guard *)
{
    u64 key = PRIV1_KEY(reg);
    if ((m_state & 0x100000000UL) != 0)
        return merge_priv1(m_shadow, key, value, true);
    return merge_priv1(m_shadow, key, value, false);
}

static inline volatile u32 &problem_word(spe_hw *hw, u64 off)
{
    u64 ps = (u64)hw->m_ps + 0x40000;
    return *(volatile u32 *)(ps + off);
}

u64 logical_spe::write_problem_state(u64 off, u64 value, u64, spe_lock_guard *)
{
    u32 *v = (u32 *)value;
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(hw == 0, 0))
        return LV1_STATUS(1, -11);
    problem_word(hw, off) = *v;
    return 0;
}

u64 logical_spe::read_priv2(u64 reg, u64 out, u64, spe_lock_guard *)
{
    u64 *v = (u64 *)out;
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(hw == 0, 0))
        return LV1_STATUS(1, -11);
    u64 off = reg + 0x60000;
    switch (off) {
    case 0x63000:
        *v = REG64(hw->m_ps, off);
        break;
    case 0x64000:
        eieio();
        *v = (u32)REG64(hw->m_ps, off);
        break;
    default:
        return LV1_STATUS(2, -19);
    }
    return 0;
}

u64 logical_spe::write_priv2(u64 reg, u64 v, u64, spe_lock_guard *)
{
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(hw == 0, 0))
        return LV1_STATUS(1, -11);
    if (__builtin_expect(reg != 0x3000, 0))
        return LV1_STATUS(2, -19);
    REG64(hw->m_ps, 0x63000) = v;
    return 0;
}

u64 logical_spe::slb_op(u64 op, u64 index, u64 in, spe_lock_guard *)
{
    u64 *v = (u64 *)in;
    spe_shadow *s = m_shadow;
    if (op == 0) {
        spe_hw *hw = s->m_hw;
        if (hw != 0) {
            spe_slb *e = &s->m_slb[index];
            if (e->esid & 0x8000000) {
                REG64(hw->m_ps, 0x61120) = (e->esid & ~0xFFFFFFFUL) | ((e->vsid << 20) & 0x8000000);
                eieio();
                hw = s->m_hw;
            }
            REG64(hw->m_ps, 0x61108) = index;
            eieio();
            REG64(hw->m_ps, 0x61118) = v[1];
            eieio();
            REG64(hw->m_ps, 0x61110) = v[0];
            eieio();
        }
        spe_slb *e = &s->m_slb[index];
        e->esid = v[0];
        e->vsid = v[1];
    } else if (op == 1) {
        v[1] = 0;
        v[0] = 0;
    } else if (op == 2) {
        memset_stub(s->m_slb, 0, sizeof s->m_slb);
        if (s->m_hw != 0)
            s->m_hw->clear_slbs();
    } else if (op == 3) {
        u64 esid = *v;
        if (s->m_hw != 0) {
            REG64(s->m_hw->m_ps, 0x61120) = esid;
            eieio();
        }
        for (spe_slb *e = s->m_slb; e != s->m_slb + 8; e++)
            if (((esid ^ e->esid) & ~0xFFFFFFFUL) == 0) {
                u64 x = ((u32)esid ^ ((u32)e->vsid << 20)) & 0x8000000;
                if (x == 0) {
                    e->vsid = x;
                    e->esid = x;
                }
            }
    }
    return 0;
}

u64 logical_spe::set_interrupt_mask(u64 cls, u64 mask, u64, spe_lock_guard *)
{
    spe_irq_source *src = m_outlets[cls]->m_source;
    if (__builtin_expect(src->set_mask(mask & g_spe_class_masks[cls]) != 0, 0))
        return LV1_STATUS(1, -11);
    return 0;
}

u64 logical_spe::clear_interrupt(u64 cls, u64 bits, u64 stat, spe_lock_guard *)
{
    if (__builtin_expect((m_state & 0x100000000UL) != 0, 1)) {
        if (cls == 1 && (bits & 2) != 0) {
            u64 dsisr = stat & 0x4E400000;
            spe_shadow *s = m_shadow;
            REG64(s->m_page, 0x610) = dsisr;
            spe_hw *hw = s->m_hw;
            if (__builtin_expect(hw != 0, 1))
                REG64(hw->m_priv1, 0x610) = dsisr;
        }
        m_outlets[cls]->m_source->clear(bits & g_spe_class_masks[cls]);
    }
    return 0;
}

u64 logical_spe::interrupt_status(u64 p0, u64 p1, u64 p2, spe_lock_guard *)
{
    u64 *c0 = (u64 *)p0, *c1 = (u64 *)p1, *c2 = (u64 *)p2;
    if (__builtin_expect((m_state & 0x100000000UL) != 0, 1)) {
        *c0 = m_outlets[0]->m_source->status() & 0xFFFFFFFEFFFFFFF7UL;
        *c1 = m_outlets[1]->m_source->status();
        *c2 = m_outlets[2]->m_source->status();
    } else {
        *c0 = 0;
        *c1 = 0;
        *c2 = 0;
    }
    return 0;
}

u64 logical_spe::class_status(u64 cls, u64 out, u64, spe_lock_guard *)
{
    u64 *v = (u64 *)out;
    if (__builtin_expect((m_state & 0x100000000UL) != 0, 1))
        *v = m_outlets[cls]->m_source->status() & g_spe_class_masks[cls];
    else
        *v = 0;
    return 0;
}

u64 logical_spe::set_outlet(u64 outlet, u64 mask, u64, spe_lock_guard *)
{
    io_irq_outlet *o = (io_irq_outlet *)outlet;
    if ((mask & ~m_outlet_allowed) != 0)
        return LV1_STATUS(2, -17);
    if (o != 0)
        o->add_ref();
    io_irq_outlet *old = m_outlet;
    m_outlet = o;
    if (old != 0)
        old->release();
    m_outlet_mask = mask;
    return 0;
}

u64 logical_spe::outlet_id(u64 cls, u64 out, u64, spe_lock_guard *)
{
    *(u64 *)out = m_outlets[cls]->m_entry.m_id;
    return 0;
}

u64 logical_spe::invalidate_tlb(u64, u64, u64, spe_lock_guard *)
{
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(hw == 0, 0))
        return LV1_STATUS(1, -11);
    REG64(hw->m_priv1, 0x540) = 0x4000000000000000UL;
    return 0;
}

u64 logical_spe::read_problem_state(u64 off, u64 out, u64, spe_lock_guard *)
{
    u32 *v = (u32 *)out;
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(hw == 0, 0))
        return LV1_STATUS(1, -11);
    *v = problem_word(hw, off);
    return 0;
}

extern char g_logical_spe_class[];

logical_spe::logical_spe(u64 *status, lpar *l, auto_release_object *parent,
                         u64 initial, u64 state)
    : lpar_object(status, g_logical_spe_class, l, 0)
{
    m_spe = 0;
    m_shadow = 0;
    m_outlets[0] = 0;
    m_outlets[1] = 0;
    m_outlets[2] = 0;
    m_outlet = 0;
    m_outlet_mask = 0;
    m_outlet_allowed = 0;
    m_failed = 0;
    m_parent = parent;
    if (parent != 0)
        parent->add_ref();
    m_context = 0;
    m_state = state;
    m_initial_state = initial;
    m_node = 0;
    lpar_context *c = t_lpar_context;
    m_lock = 0;
    m_context = c;
    lpar_event_node *n = new (sizeof(lpar_event_function))
        lpar_event_node(&c->m_events, (lpar_event_function *)0, spe_lpar_event);
    if (n != 0) {
        m_node = n;
    } else {
        m_node = 0;
        m_failed = 1;
    }
}

logical_spe::~logical_spe()
{
    lpar_event_node *n = m_node;
    if (n != 0)
        m_context->m_events.remove(n);
    auto_release_object *p = m_parent;
    m_parent = 0;
    if (p != 0) {
        p->release();
        if (m_parent != 0)
            m_parent->release();
    }
    if (m_outlet != 0)
        m_outlet->release();
}

#define STATE_CODE(l)   (*(u64 *)((l)->m_shadow->m_page + 0xf00))
static inline void set_state_inline(logical_spe *l, u64 state, u64 code)
{
    lwsync();
    l->m_state = state;
    if (code != (u64)-1)
        STATE_CODE(l) = code;
    else switch (state & 0x1300000000UL) {
    case 0:
        STATE_CODE(l) = 0;
        break;
    case 0x100000000UL:
    case 0x300000000UL:
        STATE_CODE(l) = 3;
        break;
    case 0x200000000UL:
        STATE_CODE(l) = 2;
        break;
    case 0x1000000000UL:
        STATE_CODE(l) = 0;
        break;
    }
    lwsync();
}

void logical_spe::release_spe()
{
    spe_shadow *s = m_shadow;
    physical_spe *p = m_spe;
    u64 state = m_initial_state;
    m_spe = 0;
    s->m_hw = 0;
    set_state_inline(this, state, (u64)-1);
    p->release_context();
}

static inline void tell(lf_list *l, logical_spe *s, int event)
{
    u64 *prev = &l->m_head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        spe_event_node *n = (spe_event_node *)(cur & ~1UL);
        u64 next = n->m_next;
        int marked = next & 1;
        if (__builtin_expect(marked != 0, 0)) {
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

u64 logical_spe::destroy(u64, u64, u64, spe_lock_guard *g)
{
    tell(&m_watchers, this, 2);
    stopping(g, 2);
    tell(&m_watchers, this, 3);
    give(g);
    set_msr((u16)g->m_msr);
    g->m_held = false;
    auto_release_object *p = m_parent;
    m_parent = 0;
    if (p != 0)
        p->release();
    partition_object_unpublish(this);
    for (int i = 0; i != 3; i++) {
        io_irq_outlet_destroy(m_outlets[i]);
        m_outlets[i] = 0;
    }
    return 0;
}

u64 raw_spe::release_physical()
{
    if (m_index == (u64)-1)
        return 5;
    u64 r = g_spe_pool->release(m_index);
    m_index = (u64)-1;
    return r;
}

raw_spe::raw_spe(lpar *l, auto_release_object *parent, u64 initial, u64 state,
                 u64 *status)
    : logical_spe(status, l, parent, initial, state)
{
    m_index = (u64)-1;
}

u64 raw_spe::bind(u64 index)
{
    if (m_index != (u64)-1)
        return 5;
    spe_pool *pool = g_spe_pool;
    u64 r = pool->reserve(this, index, m_owner.get()->m_entry.m_id);
    if (r != 0)
        return r;
    m_index = index;
    physical_spe *p = 0;
    if (index <= 7)
        p = pool->m_spes[index];
    m_spe = p;
    m_shadow->m_hw = &p->m_hw;
    p->set_context(this);
    return 0;
}
