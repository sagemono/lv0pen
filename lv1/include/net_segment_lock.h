#ifndef LV1_NET_SEGMENT_LOCK_H
#define LV1_NET_SEGMENT_LOCK_H

class segment_lock {
public:
    spin_lock *m_lock;
    u32 m_msr;

    static void take(spin_lock *l, u32 msr)
    {
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    segment_lock(spin_lock *l) : m_lock(l)
    {
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
        take(l, msr);
    }
    ~segment_lock() { release(); }
    void release()
    {
        __asm__ volatile("lwsync" ::: "memory");
        m_lock->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr) : "memory");
    }
    void acquire() { take(m_lock, m_msr); }
};

#endif
