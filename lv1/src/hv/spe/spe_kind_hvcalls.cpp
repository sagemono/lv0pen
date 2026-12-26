#include "vas.h"
#include "isolated_spe.h"
#include "hvcall.h"
#include "section.h"
#include "hvcall_record.h"
#include "unit_counter.h"

#define LV1_ILLEGAL_PARAMETER   (-17)

extern "C" void *memcpy(void *, const void *, unsigned long) __asm__("_Z11memcpy_stubPvPKvm");

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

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

static inline u64 initial_state_of(iso_spe *) { return 0x3000000000000UL; }
static inline u64 initial_state_of(isolated_spe *) { return 0x2000000000000UL; }
template <class T> static inline T *kind_of(logical_spe *s)
{
    if (s == 0 || __builtin_expect(s->m_initial_state != initial_state_of((T *)0), 0))
        return 0;
    return static_cast<T *>(s);
}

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
            r = (kind_of<T>(s)->*m)(a, b, c, &g);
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

template u64 call_locked_as<iso_spe>(logical_spe *, u64 (iso_spe::*)(u64, u64, u64, spe_lock_guard *),
                                     u64, u64, u64);
template u64 call_locked_as<isolated_spe>(logical_spe *, u64 (isolated_spe::*)(u64, u64, u64, spe_lock_guard *),
                                        u64, u64, u64);

static inline logical_spe *find_spe(lpar *p, u64 id)
{
    lpar_object *o = (lpar_object *)table_get(&p->m_objects, id);
    logical_spe *s = o != 0 && o->m_class == g_logical_spe_class ? (logical_spe *)(void *)o : 0;
    if (__builtin_expect(s == 0, 0))
        return 0;
    return s;
}
static inline isolated_spe *kernel_spe_of(logical_spe *s)
{
    if (s == 0 || s->m_initial_state != 0x2000000000000UL)
        return 0;
    return static_cast<isolated_spe *>(s);
}

u64 construct_logical_spe(u64 shift0, u64 shift1, u64 shift2, u64 shift3, u64 shift4,
                          u64 region_id, u64 kind, u64 *ls, u64 *priv2, u64 *ps,
                          u64 *unused, u64 *shadow, u64 *id)
{
    if (shift0 - 12 > 49)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    if (shift1 - 12 > 49)
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (shift2 - 12 > 49)
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
    if (shift3 - 12 > 49)
        return LV1_STATUS(8, LV1_ILLEGAL_PARAMETER);
    if (shift4 - 12 > 49)
        return LV1_STATUS(16, LV1_ILLEGAL_PARAMETER);
    if (shift0 > 48 || shift1 > 48 || shift2 > 48 || shift3 > 48 || shift4 > 48)
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    lpar *p = t_partition;
    lpar_object *o = (lpar_object *)table_get(&p->m_objects, region_id);
    vas *r = static_cast<vas *>(o);
    if (o == 0 || o->m_class != g_memory_region_class || r == 0 || !r->is_mappable())
        return LV1_STATUS(32, LV1_NO_ENTRY);
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    *unused = 0;
    switch (kind) {
    case 0:
        return managed_spe_create(p, r, shift4, id, ls, priv2, ps, shadow);
    case 1:
        if (rc != 0)
            return rc;
        if (g_iso_scheduler->m_spe == 0)
            return LV1_STATUS(0, -16);
        return isolated_spe_create(p, r, shift4, id, ls, priv2, ps, shadow);
    case 2:
        if (rc != 0)
            return rc;
        return iso_spe_create(p, r, shift4, id, ls, priv2, ps, shadow);
    }
    return LV1_STATUS(64, LV1_ILLEGAL_PARAMETER);
}

u64 write_spe_priv2(u64 id, u64 reg, u64 value)
{
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    logical_spe *s = find_spe(p, id);
    if (__builtin_expect(s == 0 || s->m_initial_state == 0x1000000000000UL, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::write_priv2, reg, value, 0);
}

u64 lv1_write_spe_priv2(u64 id, u64 reg, u64 value)
{
    hvcall_gate gate;
    return write_spe_priv2(id, reg, value);
}

u64 lv1_construct_logical_spe(u64 shift0, u64 shift1, u64 shift2, u64 shift3, u64 shift4,
                              u64 region_id, u64 kind)
{
    hvcall_gate gate;
    u64 priv2, ps, ls, unused, shadow, id;
    u64 r = construct_logical_spe(shift0, shift1, shift2, shift3, shift4, region_id, kind,
                                  &ls, &priv2, &ps, &unused, &shadow, &id);
    t_hv_thread.out[0] = priv2;
    t_hv_thread.out[5] = id;
    t_hv_thread.out[1] = ps;
    t_hv_thread.out[2] = ls;
    t_hv_thread.out[3] = unused;
    t_hv_thread.out[4] = shadow;
    return r;
}

u64 spe_slb_op(u64 id, u64 op, u64 index, u64 esid, u64 vsid)
{
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    if (__builtin_expect(op > 3, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(index > 7, 0))
        return LV1_STATUS(4, -15);
    logical_spe *s = find_spe(p, id);
    if (s == 0 || s->m_initial_state == 0x1000000000000UL)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 v[2];
    v[0] = esid;
    v[1] = vsid;
    return s->call_locked(&logical_spe::slb_op, op, index, (u64)v);
}

u64 lv1_spe_slb_op(u64 id, u64 op, u64 index, u64 esid, u64 vsid)
{
    hvcall_gate gate;
    return spe_slb_op(id, op, index, esid, vsid);
}

static inline u64 start_iso(logical_spe *s, iso_spe_args a, u64 index);

static inline u64 start_isolated_spe(u64 id, iso_spe_args a, u64 index)
{
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    iso_spe *s = iso_spe::of(find_spe(p, id));
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return start_iso(s, a, index);
}

u64 lv1_stop_isolated_spe(u64 id)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    iso_spe *s = iso_spe::of(find_spe(p, id));
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return call_locked_as(s, &iso_spe::stop, 0, 0, 0);
}

u64 lv1_resume_isolated_spe(u64 id)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    iso_spe *s = iso_spe::of(find_spe(p, id));
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return call_locked_as(s, &iso_spe::resume, 0, 0, 0);
}

static inline u64 start_iso(logical_spe *s, iso_spe_args a, u64 index)
{
    return call_locked_as(s, &iso_spe::start, (u64)&a, index, 0);
}

u64 lv1_start_isolated_spe(u64 id, u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5,
                           u64 index)
{
    hvcall_gate gate;
    iso_spe_args a;
    a.a0 = a0;
    a.auth_id = 0;
    a.a[0] = a1;
    a.a[1] = a2;
    a.a[2] = a3;
    a.a[3] = a4;
    a.a[4] = a5;
    return start_isolated_spe(id, a, index);
}

u64 kernel_spe_set_timer(u64 id, u64 ticks)
{
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    if (g_iso_scheduler->m_spe == 0)
        return LV1_STATUS(0, -16);
    isolated_spe *s = kernel_spe_of(find_spe(p, id));
    bool missing = s == 0;
    bool gone = missing;
    if (__builtin_expect(gone, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return call_locked_as(s, &isolated_spe::set_timeout, ticks, 0, 0);
}

u64 lv1_set_kernel_spe_timer(u64 id, u64 ticks)
{
    hvcall_gate gate;
    return kernel_spe_set_timer(id, ticks);
}

u64 kernel_spe_destroy(u64 id)
{
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    if (g_iso_scheduler->m_spe == 0)
        return LV1_STATUS(0, -16);
    isolated_spe *s = kernel_spe_of(find_spe(p, id));
    bool missing = s == 0;
    bool gone = missing;
    if (__builtin_expect(gone, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return call_locked_as(s, &isolated_spe::stop, 0, 0, 0);
}

u64 lv1_destroy_kernel_spe(u64 id)
{
    hvcall_gate gate;
    return kernel_spe_destroy(id);
}

static inline u64 start_kernel(logical_spe *s, iso_params a)
{
    return call_locked_as(s, &isolated_spe::load, (u64)&a, 0, 0);
}

u64 kernel_spe_start_with(u64 id, iso_params a)
{
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    if (g_iso_scheduler->m_spe == 0)
        return LV1_STATUS(0, -16);
    isolated_spe *s = kernel_spe_of(find_spe(p, id));
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return start_kernel(s, a);
}

u64 lv1_start_kernel_spe(u64 id, u64 entry)
{
    hvcall_gate gate;
    iso_params a;
    a.type = 0;
    a.args[0] = entry;
    return kernel_spe_start_with(id, a);
}

u64 read_spe_priv2(u64 id, u64 reg, u64 *value)
{
    lpar *p = t_partition;
    u64 rc = check_iso_enabled(p->m_entry.m_id, 1);
    if (__builtin_expect(rc != 0, 0))
        return rc;
    logical_spe *s = find_spe(p, id);
    if (__builtin_expect(s == 0 || s->m_initial_state == 0x1000000000000UL, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return s->call_locked(&logical_spe::read_priv2, reg, (u64)value, 0);
}

u64 lv1_read_spe_priv2(u64 id, u64 reg)
{
    hvcall_gate gate;
    u64 v;
    u64 r = read_spe_priv2(id, reg, &v);
    t_hv_thread.out[0] = v;
    return r;
}

HVCALL_RECORD(g_hvcall_57, 57, lv1_construct_logical_spe);
HVCALL_RECORD(g_hvcall_168, 168, lv1_write_spe_priv2);
HVCALL_RECORD(g_hvcall_167, 167, lv1_read_spe_priv2);
HVCALL_RECORD(g_hvcall_99, 99, lv1_start_kernel_spe);
HVCALL_RECORD(g_hvcall_137, 137, lv1_destroy_kernel_spe);
HVCALL_RECORD(g_hvcall_138, 138, lv1_set_kernel_spe_timer);
HVCALL_RECORD(g_hvcall_209, 209, lv1_start_isolated_spe);
HVCALL_RECORD(g_hvcall_200, 200, lv1_resume_isolated_spe);
HVCALL_RECORD(g_hvcall_201, 201, lv1_stop_isolated_spe);
HVCALL_RECORD(g_hvcall_62, 62, lv1_spe_slb_op);
static iosys_unit s_iosys_unit;
