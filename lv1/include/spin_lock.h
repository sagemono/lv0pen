#ifndef LV1_SPIN_LOCK_H
#define LV1_SPIN_LOCK_H

typedef unsigned long u64;
typedef unsigned int u32;

class spin_lock {
public:
    volatile u32 m_word;

    spin_lock() : m_word(0) { }

    static u32 swap(volatile u32 *p, u64 v)
    {
        u32 old;
        __asm__ volatile("1: lwarx %0,0,%1\n\tstwcx. %2,0,%1\n\tbne- 1b"
                         : "=&r"(old) : "r"(p), "r"(v) : "cr0", "memory");
        return old;
    }

    static u32 disable_and_swap(volatile u32 *p)
    {
        u32 old;
        __asm__ volatile("li 0,1\n\tmtmsrd 0,1\n1:\tlwarx %0,0,%1\n\tstwcx. 0,0,%1\n\tbne- 1b"
                         : "=&r"(old) : "r"(p) : "r0", "cr0");
        return old;
    }

#ifdef SPIN_LOCK_PTR_REF
    class lock_ptr {
    public:
        spin_lock *m_ptr;

        lock_ptr(spin_lock *l) : m_ptr(l) { }
        spin_lock *operator->() const { return m_ptr; }
        spin_lock *get() const { return m_ptr; }
    };
#endif

    class lock {
    public:
        spin_lock *m_lock;
        u32 m_msr;
        bool m_held;

#ifdef SPIN_LOCK_LATE_LOCK
        lock() { }
#endif
#ifdef SPIN_LOCK_PTR_REF
        lock(const lock_ptr &l) : m_lock(l.get()), m_held(true)
#else
        lock(spin_lock *l) : m_lock(l), m_held(true)
#endif
        {
            u64 msr;
            __asm__ volatile("mfmsr %0" : "=r"(msr));
            __asm__("" : : "m"(*this));
            m_msr = msr;
            acquire_internal();
        }
        ~lock()
        {
#ifndef SPIN_LOCK_PLAIN_DTOR
            __asm__("" : "+m"(*this));
#endif
            if (__builtin_expect(m_held, 1))
                release_internal();
        }

        void acquire_internal()
        {
        retry:
            if (__builtin_expect(disable_and_swap(&m_lock->m_word) != 0, 0)) {
                __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
                __asm__ volatile("mr 1,1");
                while (__builtin_expect(m_lock->m_word != 0, 0))
                    ;
                __asm__ volatile("mr 2,2");
                goto retry;
            }
        }
        void release_internal()
        {
            spin_lock *l = m_lock;
            u32 msr = m_msr;
            __asm__ volatile("lwsync" ::: "memory");
            l->m_word = 0;
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
        }
        void release()
        {
            release_internal();
            m_held = false;
#ifndef SPIN_LOCK_PLAIN_DTOR
            __asm__("" : "+m"(*this));
#endif
        }
        void acquire()
        {
            acquire_internal();
            m_held = true;
        }
    };

#ifdef SPIN_LOCK_LATE_LOCK
#ifdef SPIN_LOCK_PTR_ARG
    class lock_ptr {
    public:
        spin_lock *m_ptr;

        lock_ptr(spin_lock *l) : m_ptr(l) { }
        spin_lock *operator->() const { return m_ptr; }
        spin_lock *get() const { return m_ptr; }
    };
#endif
    class late_lock : public lock {
    public:
#ifdef SPIN_LOCK_PTR_ARG
        late_lock(lock_ptr l)
#else
        late_lock(spin_lock *l)
#endif
        {
            u64 msr;
            __asm__ volatile("mfmsr %0" : "=r"(msr));
            __asm__("" : : "m"(*this));
            m_msr = msr;
        retry:
            if (__builtin_expect(disable_and_swap(&l->m_word) != 0, 0)) {
                __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
                __asm__ volatile("mr 1,1");
                while (__builtin_expect(l->m_word != 0, 0))
                    ;
                __asm__ volatile("mr 2,2");
                goto retry;
            }
            __asm__ volatile("" : : : "memory");
#ifdef SPIN_LOCK_PTR_ARG
            m_lock = l.get();
#else
            m_lock = l;
#endif
            m_held = true;
        }
    };
#endif

    class holder {
    public:
        spin_lock *m_lock;
        u32 m_msr;
        bool m_held;

        holder(spin_lock *l)
        {
            register u64 msr __asm__("r0");
            __asm__ volatile("mfmsr %0" : "=r"(msr));
            u64 saved = msr;
            m_msr = saved;
            __asm__("" : : "m"(*this));
        retry:
            if (__builtin_expect(disable_and_swap(&l->m_word) != 0, 0)) {
                __asm__ volatile("mtmsrd %0,1" : : "r"(saved));
                __asm__ volatile("mr 1,1");
                while (__builtin_expect(l->m_word != 0, 0))
                    ;
                __asm__ volatile("mr 2,2");
                goto retry;
            }
            __asm__ volatile("" : : : "memory");
            m_lock = l;
            m_held = true;
        }
        ~holder()
        {
            if (__builtin_expect(m_held, 1)) {
                spin_lock *l = m_lock;
                u32 msr = m_msr;
                __asm__ volatile("lwsync" ::: "memory");
                l->m_word = 0;
                __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
            }
        }
    };

    class guard {
    public:
        spin_lock *m_lock;
        u32 m_msr;

        guard(spin_lock *l) : m_lock(l)
        {
            register u64 msr __asm__("r0");
            __asm__ volatile("mfmsr %0" : "=r"(msr));
            m_msr = msr;
        retry:
            if (__builtin_expect(disable_and_swap(&m_lock->m_word) != 0, 0)) {
                __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
                __asm__ volatile("mr 1,1");
                while (__builtin_expect(m_lock->m_word != 0, 0))
                    ;
                __asm__ volatile("mr 2,2");
                goto retry;
            }
        }
        ~guard()
        {
            spin_lock *l = m_lock;
            u32 msr = m_msr;
            __asm__ volatile("lwsync" ::: "memory");
            l->m_word = 0;
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
        }
    };
};

#endif
