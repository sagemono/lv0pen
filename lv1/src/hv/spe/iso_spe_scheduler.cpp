#include "isolated_spe.h"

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

u64 spe_pool::reserve(logical_spe *s, u64 index, u64 lpar_id)
{
    held_lock g(&m_lock);
    u64 r;
    if (index >= m_count) {
        r = 6;
    } else {
        r = 4;
        if (m_owners[index] == 0) {
            if (__builtin_expect(m_kinds[index] == 2 && check_iso_enabled(lpar_id, 2) != 0, 0)) {
                r = 6;
            } else {
                r = 2;
                if (__builtin_expect(g_iso_slot->try_acquire(m_spes[index]), 1)) {
                    bool running = false;
                    spe_hw *hw = &m_spes[index]->m_hw;
                    spu_is_running(spu_id_of(hw), &running);
                    if (running) {
                        spe_exit_isolation(hw);
                        m_spes[index]->reset();
                    }
                    r = 0;
                    m_owners[index] = s;
                }
            }
        }
    }
    return r;
}

u64 spe_pool::release(u64 index)
{
    held_lock g(&m_lock);
    u64 r = 6;
    if (index < m_count) {
        r = 3;
        if (m_owners[index] != 0) {
            m_owners[index] = 0;
            g_iso_slot->release(m_spes[index]);
            r = 0;
        }
    }
    return r;
}

u64 iso_scheduler::dequeue(iso_node *n, int queue)
{
    held_lock g(&m_lock);
    u64 r = m_queues[queue].remove(n);
    if (r == 0 && m_active-- == 1)
        g_iso_slot->release(m_spe);
    return r;
}

u64 iso_scheduler::enqueue(iso_node *n, int queue)
{
    held_lock g(&m_lock);
    if (m_active == 0 && !g_iso_slot->try_acquire(m_spe))
        return 2;
    m_queues[queue].append(n);
    m_active++;
    return 0;
}

void iso_schedule(int done)
{
    iso_scheduler *s = g_iso_scheduler;
    if (done == 1) {
        held_lock g(&s->m_lock);
        s->m_busy = 0;
        if (--s->m_active == 0)
            g_iso_slot->release(s->m_spe);
    }
    for (;;) {
        isolated_spe *spe;
        {
            held_lock g(&s->m_lock);
            iso_node *n = s->m_queues[0].front();
            if (n == 0) {
                n = s->m_queues[1].front();
                if (n == 0)
                    return;
            }
            spe = isolated_spe::of(n->m_owner);
        }
        held_lock gs(&spe->m_lock);
        held_lock g(&s->m_lock);
        if (s->m_busy == 1)
            return;
        iso_node *n = s->m_queues[0].front();
        if (n == 0) {
            n = s->m_queues[1].front();
            if (n == 0)
                return;
        }
        if (n->m_owner == spe) {
            if (s->m_queues[0].pop_front() != 0 || s->m_queues[1].pop_front() != 0)
                s->m_active--;
            if (spe->start(s->m_spe) == 0) {
                s->m_active++;
                s->m_busy = 1;
                return;
            }
        }
    }
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
