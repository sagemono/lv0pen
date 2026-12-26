#define SPU_MANAGEMENT_UNIT
#include "ref.h"
#include "spin_lock.h"
#include "console.h"
#include "logical_spe.h"
#include "unit_counter.h"
#include "addr_pair.h"

static iosys_unit s_iosys_unit;
static second_unit s_second_unit;

typedef unsigned char u8;
typedef unsigned short u16;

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

void spe_delay();

struct sched_thread {
    char pad0[0x40];
    void *m_queue;
    char pad48[0x54 - 0x48];
    int m_suspend;
};
void run_queue__remove(void *queue, sched_thread *t);
void run_queue__push_front(void *queue, sched_thread *t);
void run_queue__schedule(void *queue);
void ppe_context__wake(void *self);

struct hv_sched {
    spin_lock m_lock;
    char pad4[0x28 - 4];
    void *m_run_queue;
};
struct hv_cpus {
    char pad0[0x40];
    hv_sched *sched;
};
struct hv_thread_state {
    char pad0[0x5d8];
    hv_cpus *cpus;
    char pad5e0[0x72d - 0x5e0];
    u8 cpu;
};
extern __thread hv_thread_state t_hv_thread;

struct vpu_owner {
    char pad0[0x90];
    u64 m_failed;
};
class spu_management_vpu {
public:
    vpu_owner *m_owner;
    sched_thread *m_thread;
    void (*m_job)(spu_management_vpu *v, void *arg);
    void *m_arg;
    u32 m_given;

    void run();
    u64 submit(void (*job)(spu_management_vpu *, void *), void *arg);
};

static inline void release_early(spin_lock::lock &g)
{
    spin_lock *l = g.m_lock;
    u32 msr = g.m_msr;
    __asm__ volatile("lwsync" ::: "memory");
    l->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
    g.m_held = false;
}

static inline void *run_queue_of(hv_sched *s)
{
    u64 var, start;
    ADDR_PAIR(var, start, g_tls_start, g_tls_start);
    return (void *)(var + (u64)s->m_run_queue - start);
}

void spu_management_vpu::run()
{
    if (__builtin_expect(m_owner->m_failed != 0, 0))
        abend("construction of SPU management VPU failed");
    u32 done = 0;
    u64 self = (u64)&t_hv_thread;
    if (((hv_thread_state *)self)->cpu != 0) {
        ppe_context__wake((hv_thread_state *)self);
        return;
    }
    for (;;) {
        section_list *l;
        section_record *r = &t_section;
        {
            hv_sched *s = ((hv_thread_state *)self)->cpus->sched;
            spin_lock::lock g(&s->m_lock);
            void (*job)(spu_management_vpu *, void *) = m_job;
            if (job != 0) {
                void *arg = m_arg;
                m_job = 0;
                release_early(g);
                job(this, arg);
                g.acquire();
                done++;
            }
            sched_thread *t = m_thread;
            if (++t->m_suspend == 0)
                run_queue__remove(t->m_queue, t);
            run_queue__schedule(run_queue_of(((hv_thread_state *)self)->cpus->sched));
            l = t_sections;
            section_record *prev = (section_record *)l;
            section_record *p;
            while (__builtin_expect((p = prev->next) != r, 0))
                prev = p;
            section_record *next = r->next;
            prev->next = next;
            if (__builtin_expect(next == 0, 1))
                l->oldest = prev->time;
        }
        while (done >= *(volatile u32 *)&m_given)
            ;
        section_msr(0);
        l = t_sections;
        u64 tb = section_time_base();
        section_record *first = l->first;
        l->first = r;
        r->time = tb;
        r->next = first;
        if (__builtin_expect(first == 0, 1))
            l->oldest = tb;
        section_msr(0xffff);
    }
}

void spu_management_vpu_entry(spu_management_vpu *v)
{
    v->run();
}

static inline u32 atomic_add(u32 *p, int d)
{
    u32 old, t;
    __asm__ volatile("1: lwarx %0,0,%2\n\tadd %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(p), "r"(d) : "cr0", "memory");
    return old;
}

u64 spu_management_vpu::submit(void (*job)(spu_management_vpu *, void *), void *arg)
{
    hv_sched *s = t_hv_thread.cpus->sched;
    spin_lock::lock g(&s->m_lock);
    u64 r = 2;
    if (__builtin_expect(m_job == 0, 1)) {
        m_job = job;
        m_arg = arg;
        atomic_add(&m_given, 1);
        sched_thread *t = m_thread;
        if (--t->m_suspend == -1)
            run_queue__push_front(t->m_queue, t);
        run_queue__schedule(run_queue_of(s));
        r = 0;
    }
    return r;
}

static inline void stop_spu(spe_hw *hw)
{
    if (REG32(hw->m_ps, 0x44024) & 1) {
        REG32(hw->m_ps, 0x4401c) = 0;
        do {
            spe_delay();
            eieio();
        } while (REG32(hw->m_ps, 0x44024) & 1);
    }
}

void physical_spe::reset()
{
    spe_hw *hw = &m_hw;
    stop_spu(hw);
    REG32(hw->m_ps, 0x44034) = 0;
    hw->mask_interrupts();
    REG64(hw->m_priv1, 0x600) = 0;
    REG64(hw->m_ps, 0x64078) = 0;
    hw->load_registers(0, 5);
    REG64(hw->m_ps, 0x63000) = 1;
    hw->wait_any(0x300);
    REG64(hw->m_ps, 0x63000) = 0x8000;
    hw->wait_all(0x3000000);
    hw->load_registers(6, 6);
    REG64(hw->m_priv1, 0) = 33;
    REG64(hw->m_ps, 0x63000) = 0x100000000UL;
    hw->wait_clear(0x300);
    hw->load_registers(7, 8);
    hw->load_registers(10, 11);
    hw->load_registers(9, 9);
    for (u64 n = hw->stopped(); n != 0; n--) {
        eieio();
        (void)REG64(hw->m_ps, 0x64000);
    }
    REG64(hw->m_ps, 0x64040) = 0;
    REG64(hw->m_ps, 0x64058) = 0x3FFFF;
    hw->load_registers(12, 14);
    hw->clear_interrupt_status();
    hw->invalidate_tlb();
    REG64(hw->m_priv1, 0x710) = 0;
    REG64(hw->m_priv1, 0x610) = 0;
}

class spe_handler {
public:
    virtual void v0();
    virtual void v1();
    virtual void v2();
    virtual void v3();
    virtual void changed(int what);
};

static inline u32 cas(volatile u32 *p, u32 old, u32 v)
{
    u32 seen;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(seen) : "r"(p), "r"(old), "r"(v) : "cr0", "memory");
    return seen;
}
static inline void take(volatile u32 *l, u16 msr)
{
    while (cas(l, 0, 1) != 0) {
        set_msr(msr);
        __asm__ volatile("mr 1,1");
        while (*l != 0)
            ;
        __asm__ volatile("mr 2,2");
        set_msr(0);
    }
    __asm__ volatile("isync" ::: "memory");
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
static inline void give(volatile u32 *l)
{
    lwsync();
    u32 old, t;
    __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(l), "r"(~1U) : "cr0", "memory");
}
static inline void give(spe_lock_guard *g)
{
    lwsync();
    u32 old, t;
    __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(g->m_lock), "r"(~1U) : "cr0", "memory");
}

extern physical_spe *g_physical_spes[8];

void suspend_partition_spes(lpar *l)
{
    physical_spe *held[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
    u64 saved[8];
    for (int i = 0; i != 8; i++) {
        physical_spe *p = g_physical_spes[i];
        if (p == 0 || p->m_context == 0)
            continue;
        logical_spe *c = (logical_spe *)p->m_context;
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        set_msr(0);
        take(&c->m_lock, msr);
        if (c->m_spe == p && c->m_owner.m_ptr == l) {
            c->m_state |= 0x4000000000UL;
            lwsync();
            held[i] = p;
        }
        give(&c->m_lock);
        set_msr((u16)msr);
    }
    for (int i = 0; i != 8; i++)
        if (held[i] != 0) {
            saved[i] = REG64(held[i]->m_hw.m_priv1, 0);
            REG64(held[i]->m_hw.m_priv1, 0) = 1;
        }
    for (int k = 0; k != 2; k++) {
        for (int i = 0; i != 8; i++)
            if (held[i] != 0)
                REG64(held[i]->m_hw.m_ps, 0x63000) = 0x8000;
        for (int i = 0; i != 8; i++)
            if (held[i] != 0)
                held[i]->m_hw.wait_all(0x3000000);
    }
    for (int i = 0; i != 8; i++)
        if (held[i] != 0) {
            stop_spu(&held[i]->m_hw);
            REG64(held[i]->m_hw.m_priv1, 0) = saved[i];
        }
    for (int i = 0; i != 8; i++) {
        if (held[i] == 0)
            continue;
        logical_spe *c = (logical_spe *)g_physical_spes[i]->m_context;
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        set_msr(0);
        take(&c->m_lock, msr);
        lwsync();
        c->m_state &= ~0x4000000000UL;
        give(&c->m_lock);
        set_msr((u16)msr);
    }
}

void spe_notify_handler(void *, u64 status, logical_spe *c)
{
    spe_handler *h = (spe_handler *)c->m_next;
    if (__builtin_expect(h != 0, 1))
        h->changed((status >> 16) & 0xff);
}

#define STATE_CODE(l)   (*(u64 *)((l)->m_shadow->m_page + 0xf00))
void logical_spe::set_state(u64 state, u64 code)
{
    lwsync();
    m_state = state;
    if (code != (u64)-1)
        STATE_CODE(this) = code;
    else switch (state & 0x1300000000UL) {
    case 0:
        STATE_CODE(this) = 0;
        break;
    case 0x100000000UL:
    case 0x300000000UL:
        STATE_CODE(this) = 3;
        break;
    case 0x200000000UL:
        STATE_CODE(this) = 2;
        break;
    case 0x1000000000UL:
        STATE_CODE(this) = 0;
        break;
    }
    lwsync();
}

void logical_spe::unlock(spe_lock_guard *g)
{
    m_state |= 0x2000000000UL;
    give(g);
    set_msr((u16)g->m_msr);
    g->m_held = false;
}

void logical_spe::lock(spe_lock_guard *g)
{
    g->m_held = true;
    set_msr(0);
    take(g);
    m_state &= ~0x2000000000UL;
}
