#ifndef LV1_SO_HASH_H
#define LV1_SO_HASH_H

#include "ref.h"
#include "cellos_std.h"

class so_hash;

class so_node : public auto_release_object {
public:
    u64 m_next;
    u32 m_key;

    so_node() { }
    ~so_node();
};

class so_segment : public auto_release_object {
public:
    int m_size;
    so_node *m_buckets[16];

#ifdef SO_HASH_UNIT
    so_segment() { m_buckets[0] = 0; }
#endif
    ~so_segment() { }
};

struct so_position {
    u64 *link;
    u64 cur;
};

static inline u32 reverse_bits(u32 v)
{
    v = ((v & 0x55555555) << 1) | ((v & 0xAAAAAAAA) >> 1);
    v = ((v & 0x33333333) << 2) | ((v & 0xCCCCCCCC) >> 2);
    v = ((v & 0x0F0F0F0F) << 4) | ((v & 0xF0F0F0F0) >> 4);
#ifdef SO_HASH_SWAP_ASM
    u32 r;
    __asm__("rotlwi %0,%1,8\n\trlwimi %0,%1,24,0,7\n\trlwimi %0,%1,24,16,23" : "=&r"(r) : "r"(v));
    return r;
#else
    return (v << 24) | ((v & 0xFF00) << 8) | ((v >> 8) & 0xFF00) | (v >> 24);
#endif
}

static inline u64 cas64(u64 *p, u64 expected, u64 v)
{
    u64 old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
    return old;
}

static inline u32 atomic_add32(volatile u32 *p, int d)
{
    u32 old, v;
    __asm__ volatile("1: lwarx %0,0,%2\n\tadd %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(v) : "r"(p), "r"(d) : "cr0", "memory");
    return v;
}

template <class T> static inline T *swap_ptr(T **p, T *v)
{
    T *old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tstdcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(p), "r"(v) : "cr0", "memory");
    return old;
}

#ifdef SO_HASH_UNIT
template <class T> class so_ref {
public:
    T *m_ptr;

    so_ref() : m_ptr(0) { swap_ptr(&m_ptr, (T *)0); }
    void reset()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
    so_ref &operator=(T *p)
    {
        T *old = swap_ptr(&m_ptr, p);
        if (p != 0)
            p->add_ref();
        if (old != 0)
            old->release();
        return *this;
    }
    operator T *() const { return m_ptr; }
    T *operator->() const { return m_ptr; }
};
#endif

class so_hash {
public:
    volatile u32 m_count;
    u64 m_status;
    volatile int m_log2;
#ifdef SO_HASH_UNIT
    so_ref<so_segment> m_dir[29];
    so_ref<so_node> m_head;
#else
    so_segment *m_dir[29];
    so_node *m_head;
#endif

    so_hash();
    virtual ~so_hash();
    void added();
    void removed();
    so_node *first();
#ifdef SO_HASH_UNIT
    inline __attribute__((used)) so_position find(so_node *start, u32 key);
#else
    so_position find(so_node *start, u32 key);
#endif
#ifdef SO_HASH_UNIT
    so_node *insert_dummy(u32 bucket, int dir, unsigned int index);
#else
    so_node *insert_dummy(u32 bucket, int dir, int index);
#endif
    so_node *bucket(u32 i, bool lookup_only);
};

#ifdef SO_HASH_UNIT
enum so_step { so_step_node, so_step_end, so_step_changed };
so_step so_iterator_next(so_position *it);
#else
int so_iterator_next(so_position *it);
#endif

#endif
