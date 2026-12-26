#ifndef LV1_LINEAR_TABLE_H
#define LV1_LINEAR_TABLE_H

#include "ref.h"
#include "spin_lock.h"

static inline u64 cntlzd(u64 v)
{
    u64 n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(v));
    return n;
}

namespace linear_table_detail {

class bucket : public auto_release_object {
public:
    u64 stride;
    u64 size;
    atomic_pointer<u64> bitmap;
    atomic_pointer<char> slots;

    bucket(u64 *status, u64 stride, u64 size);
    virtual ~bucket();

    static u64 bit_number_to_mask(unsigned int n) { return (u64)1 << n; }
    bool is_available(u64 i) const
    {
        return (bitmap[i >> 6] & bit_number_to_mask(i & 63)) != 0;
    }
    u64 slot_internal(u64 i) const { return i * stride + (u64)slots.get(); }

    bool reserve(u64 i)
    {
        u64 mask = bit_number_to_mask(i & 63);
        u64 *w = &bitmap[i >> 6];
        u64 old, t;
        __asm__ volatile("1: ldarx %0,0,%2\n\tand %1,%0,%3\n\tstdcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(t) : "r"(w), "r"(~mask) : "cr0", "memory");
        return (old & mask) != 0;
    }
    u64 find_allocated_slot(u64 n, u64 *pos) const
    {
        if (n >= size)
            return 3;
        long w = n >> 6;
        long words = size / 64;
        if ((n & 63) != 0) {
            u64 bit = ~bitmap[w] & (~(u64)0 << (n & 63));
            bit &= -bit;
            if (bit != 0) {
                *pos = w * 64 + (int)(63 - cntlzd(bit));
                return 0;
            }
            if (++w >= size / 64)
                return 3;
        }
        for (; w < words; w++) {
            u64 bit = (bitmap[w] + 1) & ~bitmap[w];
            if (bit != 0) {
                *pos = w * 64 + (int)(63 - cntlzd(bit));
                return 0;
            }
        }
        return 3;
    }
    void deallocate(u64 i)
    {
        u64 mask = bit_number_to_mask(i & 63);
        u64 *w = &bitmap[i >> 6];
        u64 old, t;
        __asm__ volatile("1: ldarx %0,0,%2\n\tor %1,%0,%3\n\tstdcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(t) : "r"(w), "r"(mask) : "cr0", "memory");
    }
};

class table {
public:
    spin_lock m_lock;
    u64 stride;
    u64 *available;
    ref<bucket> *buckets;
    int shift;
    int count;

    table(u64 *status, u64 stride, int shift, int last);
    ~table();

    u64 bucket_offset(int i) const { return i == 0 ? 0 : (u64)1 << (i + shift - 1); }
    u64 bucket_size(int i) const { return i == 0 ? (u64)1 << shift : (u64)1 << (i + shift - 1); }
    u64 bucket_extent(int i) const { return i != 0 ? (u64)1 << (i + shift - 1) : (u64)1 << shift; }

    bucket *find_bucket_internal(u64 *status, int i);
    u64 reserve(u64 id);
    u64 allocate(u64 *id);
    void deallocate(u64 id);
    u64 find_allocated_slot(u64 from, u64 *id) const;
    bool is_available(u64 id) const;

    u64 last_id() const { return bucket_extent(count - 1) + bucket_offset(count - 1) - 1; }
    u64 bucket_end(int i) const { return bucket_extent(i) + bucket_offset(i); }

    void *&at(u64 id)
    {
        if (__builtin_expect(bucket_end(count - 1) - 1 < id, 0))
            return *(void **)0;
        int i = 0;
        if ((u64)1 << shift <= id)
            i = 64 - cntlzd(id) - shift;
        bucket *b = buckets[i].get();
        if (__builtin_expect(b == 0, 0))
            return *(void **)0;
        return *(void **)((id - bucket_offset(i)) * b->stride + (u64)b->slots.get());
    }
    void *&at(u64 id) const
    {
        if (__builtin_expect(bucket_size(count - 1) + bucket_offset(count - 1) - 1 < id, 0))
            return *(void **)0;
        int i = 0;
        if ((u64)1 << shift <= id)
            i = 64 - cntlzd(id) - shift;
        bucket *b = buckets[i].get();
        if (__builtin_expect(b == 0, 0))
            return *(void **)0;
        return *(void **)((id - bucket_offset(i)) * b->stride + (u64)b->slots.get());
    }
#ifdef LINEAR_TABLE_FIND
    void *&find(u64 id)
    {
        if (__builtin_expect(bucket_offset(count - 1) + bucket_extent(count - 1) - 1 < id, 0))
            return *(void **)0;
        int i = 0;
        if ((u64)1 << shift <= id)
            i = 64 - cntlzd(id) - shift;
        bucket *b = buckets[i].get();
        if (__builtin_expect(b == 0, 0))
            return *(void **)0;
        return *(void **)((id - bucket_offset(i)) * b->stride + (u64)b->slots.get());
    }
#endif
};

}

#endif
