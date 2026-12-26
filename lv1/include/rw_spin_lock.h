#ifndef LV1_RW_SPIN_LOCK_H
#define LV1_RW_SPIN_LOCK_H

typedef unsigned long u64;
typedef unsigned int u32;

class preemption_lock {
public:
    u64 m_msr;

    preemption_lock()
    {
        __asm__ volatile("mfmsr %0" : "=r"(m_msr));
        acquire();
    }
    ~preemption_lock() { release(); }

    void acquire()
    {
        __asm__ volatile("mtmsrd %1,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop"
                         : : "m"(m_msr), "r"(0UL) : "memory");
    }
    void release()
    {
        __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop"
                         : : "r"(m_msr & 0xffff) : "memory");
    }
};

class rw_spin_lock {
public:
    volatile u32 m_word;

#ifdef RW_SPIN_LOCK_PLAIN_INIT
    rw_spin_lock() { *const_cast<u32 *>(&m_word) = 0; }
#else
    rw_spin_lock() : m_word(0) { }
#endif
    rw_spin_lock(const rw_spin_lock &) : m_word(0) { }

    static u32 fetch_add(volatile u32 *p, u32 v)
    {
        u32 old, t;
        __asm__ volatile("1: lwarx %0,0,%2\n\tadd %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(t) : "r"(p), "r"(v) : "cr0", "memory");
        return old;
    }

    static u32 compare_and_swap(volatile u32 *p, u32 old, u32 v)
    {
        u32 seen;
        __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                         : "=&r"(seen) : "r"(p), "r"(old), "r"(v) : "cr0", "memory");
        return seen;
    }

    static void fetch_and(volatile u32 *p, u32 v)
    {
        u32 old, t;
        __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(t) : "r"(p), "r"(v) : "cr0", "memory");
    }

    class writer_lock {
    public:
        rw_spin_lock *m_lock;
        bool m_held;
        preemption_lock m_preemption;

        writer_lock(rw_spin_lock *l) : m_lock(l), m_held(true) { acquire_internal(); }
        ~writer_lock()
        {
            if (m_held)
                release_internal();
        }

        void acquire_internal()
        {
            u32 seen = 0;
        retry:
            seen = compare_and_swap(&m_lock->m_word, seen, 1);
            if (seen != 0) {
                m_preemption.release();
                __asm__ volatile("mr 1,1" ::: "memory");
                while ((seen = m_lock->m_word) != 0)
                    ;
                __asm__ volatile("mr 2,2" ::: "memory");
                m_preemption.acquire();
                goto retry;
            }
            __asm__ volatile("isync" ::: "memory");
        }
        void release_internal()
        {
            __asm__ volatile("lwsync" ::: "memory");
            fetch_and(&m_lock->m_word, -2);
        }
    };

    class reader_lock {
    public:
        rw_spin_lock *m_lock;
        bool m_held;
        preemption_lock m_preemption;

        reader_lock(rw_spin_lock *l) : m_lock(l), m_held(true) { acquire_internal(); }
        ~reader_lock()
        {
            if (m_held)
                release_internal();
        }

        void acquire_internal()
        {
            if (fetch_add(&m_lock->m_word, 2) & 1) {
                m_preemption.release();
                __asm__ volatile("mr 1,1" ::: "memory");
                while (m_lock->m_word & 1)
                    ;
                __asm__ volatile("mr 2,2" ::: "memory");
                m_preemption.acquire();
            }
            __asm__ volatile("isync" ::: "memory");
        }
        void release_internal()
        {
            __asm__ volatile("lwsync" ::: "memory");
            fetch_add(&m_lock->m_word, -2);
        }
    };
};

#endif
