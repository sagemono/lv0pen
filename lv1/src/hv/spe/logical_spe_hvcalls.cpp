#include "logical_spe.h"
#include "hvcall.h"
#include "section.h"
#include "hvcall_record.h"
#include "unit_counter.h"

#define LV1_ILLEGAL_PARAMETER   (-17)

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

#define HVCALL_RESULT(n) \
    (*(u64 *)((char *)&t_hv_thread + __builtin_offsetof(hv_thread_state, out) + 8 * (n)))

extern char g_logical_spe_class[];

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

class managed_spe : public logical_spe {
public:
    u64 run(u64 index, u64, u64, spe_lock_guard *g);
    u64 stop(u64, u64, u64, spe_lock_guard *g);

    static managed_spe *cast(logical_spe *s)
    {
        if (s == 0)
            return 0;
        if (s->m_initial_state != 0x1000000000000UL)
            return 0;
        return static_cast<managed_spe *>(s);
    }
};

template <class T>
u64 call_locked_as(logical_spe *s, u64 (T::*m)(u64, u64, u64, spe_lock_guard *),
                   u64 a, u64 b, u64 c)
{
    spe_lock_guard g;
    g.m_lock = &s->m_lock;
    g.m_held = true;
    g.m_msr = get_msr();
    set_msr(0);
    take(&g);
    u64 r;
    for (;;) {
        if (__builtin_expect((s->m_state & 0x7000000000UL) == 0, 1)) {
            r = (T::cast(s)->*m)(a, b, c, &g);
            break;
        }
        if (__builtin_expect((s->m_state & 0x1000000000UL) != 0, 0)) {
            r = LV1_STATUS(1, -6);
            break;
        }
        __asm__ volatile("mr 1,1");
        give(&g);
        set_msr((u16)g.m_msr);
        g.m_held = false;
        while ((s->m_state & 0x2000000000UL) != 0)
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

static inline logical_spe *find_spe(u64 id)
{
    lpar_object *o = find_object(id);
    logical_spe *s = (logical_spe *)(void *)o;
    if (o == 0 || o->m_class != g_logical_spe_class || s == 0)
        return 0;
    return s;
}
u64 get_spe_irq_outlet(u64 id, u64 cls, u64 *out)
{
    if (__builtin_expect(cls > 2, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    logical_spe *s = find_spe(id);
    bool missing = s == 0;
    bool gone = missing;
    if (__builtin_expect(gone, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::outlet_id, cls, (u64)out, 0);
}

u64 lv1_get_spe_irq_outlet(u64 id, u64 cls)
{
    hvcall_gate gate;
    u64 v;
    u64 r = get_spe_irq_outlet(id, cls, &v);
    t_hv_thread.out[0] = v;
    return r;
}

static inline bool outlet_valid(io_irq_outlet *o)
{
    spin_lock::lock g(&o->m_lock);
    return o->m_valid;
}

static inline logical_spe *find_spe(lpar *p, u64 id)
{
    lpar_object *o = (lpar_object *)table_get(&p->m_objects, id);
    logical_spe *s = (logical_spe *)(void *)o;
    if (o == 0 || o->m_class != g_logical_spe_class || s == 0)
        return 0;
    return s;
}
static inline io_irq_outlet *find_outlet(lpar *p, u64 id)
{
    lpar_object *o = (lpar_object *)table_get(&p->m_objects, id);
    io_irq_outlet *s = o != 0 && o->m_class == g_io_irq_outlet_class ? (io_irq_outlet *)o : 0;
    if (__builtin_expect(s == 0, 0))
        return 0;
    return s;
}

u64 set_spe_transition_notifier(u64 id, u64 mask, u64 outlet)
{
    lpar *p = t_partition;
    logical_spe *s = find_spe(p, id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (outlet != 0) {
        io_irq_outlet *o = find_outlet(p, outlet);
        if (!outlet_valid(o) || o == 0 || o->m_class != g_io_irq_outlet_class
            || o->m_owner != g_io_irq_owner || !outlet_valid(o))
            return LV1_STATUS(4, LV1_NO_ENTRY);
        return s->call_locked(&logical_spe::set_outlet, (u64)o, mask, 0);
    }
    return s->call_locked(&logical_spe::set_outlet, 0, 0, 0);
}

u64 lv1_set_spe_transition_notifier(u64 id, u64 mask, u64 outlet)
{
    hvcall_gate gate;
    return set_spe_transition_notifier(id, mask, outlet);
}

static inline logical_spe *find_spe_checked(u64 id)
{
    lpar_object *o = find_object(id);
    logical_spe *s = o != 0 && o->m_class == g_logical_spe_class ? (logical_spe *)(void *)o : 0;
    if (__builtin_expect(s == 0, 0))
        return 0;
    return s;
}
static inline managed_spe *find_managed_spe(u64 id)
{
    return managed_spe::cast(find_spe_checked(id));
}

u64 lv1_disable_logical_spe(u64 id, u64 flags)
{
    hvcall_gate gate;
    if (__builtin_expect(flags != 0, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    managed_spe *s = find_managed_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return call_locked_as(s, &managed_spe::stop, 0, 0, 0);
}

u64 lv1_enable_logical_spe(u64 id, u64 index)
{
    hvcall_gate gate;
    managed_spe *s = find_managed_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return call_locked_as(s, &managed_spe::run, index, 0, 0);
}

u64 destruct_logical_spe(u64 id)
{
    logical_spe *s = find_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::destroy, 0, 0, 0);
}

u64 lv1_destruct_logical_spe(u64 id)
{
    hvcall_gate gate;
    return destruct_logical_spe(id);
}

u64 lv1_hcall_89(u64 id)
{
    hvcall_gate gate;
    managed_spe *s = find_managed_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::invalidate_tlb, 0, 0, 0);
}

u64 set_spe_privilege_state_area_1_register(u64 id, u64 reg, u64 value)
{
    managed_spe *s = find_managed_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::set_priv1, reg, value, 0);
}

u64 lv1_set_spe_privilege_state_area_1_register(u64 id, u64 reg, u64 value)
{
    hvcall_gate gate;
    return set_spe_privilege_state_area_1_register(id, reg, value);
}

u64 clear_spe_interrupt_status(u64 id, u64 cls, u64 bits, u64 stat)
{
    if (__builtin_expect(cls > 2, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    logical_spe *s = find_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::clear_interrupt, cls, bits, stat);
}

u64 lv1_clear_spe_interrupt_status(u64 id, u64 cls, u64 bits, u64 stat)
{
    hvcall_gate gate;
    return clear_spe_interrupt_status(id, cls, bits, stat);
}

u64 set_spe_interrupt_mask(u64 id, u64 cls, u64 mask)
{
    if (__builtin_expect(cls > 2, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    logical_spe *s = find_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::set_interrupt_mask, cls, mask, 0);
}

u64 lv1_set_spe_interrupt_mask(u64 id, u64 cls, u64 mask)
{
    hvcall_gate gate;
    return set_spe_interrupt_mask(id, cls, mask);
}

u64 lv1_hcall_199(u64 id)
{
    hvcall_gate gate;
    u64 c0, c1, c2;
    u64 r;
    logical_spe *s = find_spe(id);
    if (__builtin_expect(s == 0, 0))
        r = LV1_STATUS(1, LV1_NO_ENTRY);
    else
        r = s->call_locked(&logical_spe::interrupt_status, (u64)&c0, (u64)&c1, (u64)&c2);
    HVCALL_RESULT(2) = c2;
    HVCALL_RESULT(0) = c0;
    HVCALL_RESULT(1) = c1;
    return r;
}

u64 get_spe_interrupt_status(u64 id, u64 cls, u64 *out)
{
    if (__builtin_expect(cls > 2, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    logical_spe *s = find_spe(id);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::class_status, cls, (u64)out, 0);
}

u64 lv1_get_spe_interrupt_status(u64 id, u64 cls)
{
    hvcall_gate gate;
    u64 v;
    u64 r = get_spe_interrupt_status(id, cls, &v);
    t_hv_thread.out[0] = v;
    return r;
}

HVCALL_RECORD(g_hvcall_54, 54, lv1_destruct_logical_spe);
HVCALL_RECORD(g_hvcall_207, 207, lv1_enable_logical_spe);
HVCALL_RECORD(g_hvcall_65, 65, lv1_disable_logical_spe);
HVCALL_RECORD(g_hvcall_64, 64, lv1_set_spe_transition_notifier);
HVCALL_RECORD(g_hvcall_78, 78, lv1_get_spe_irq_outlet);
HVCALL_RECORD(g_hvcall_67, 67, lv1_get_spe_interrupt_status);
HVCALL_RECORD(g_hvcall_199, 199, lv1_hcall_199);
HVCALL_RECORD(g_hvcall_61, 61, lv1_set_spe_interrupt_mask);
HVCALL_RECORD(g_hvcall_66, 66, lv1_clear_spe_interrupt_status);
HVCALL_RECORD(g_hvcall_79, 79, lv1_set_spe_privilege_state_area_1_register);
HVCALL_RECORD(g_hvcall_89, 89, lv1_hcall_89);
static iosys_unit s_iosys_unit;
