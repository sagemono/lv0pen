#include "linear_table.h"
#include "cellos_std.h"

using namespace linear_table_detail;

#define LINEAR_TABLE_FULL 0x13C267C63F444F01UL

bucket::bucket(u64 *status, u64 stride, u64 size)
    : stride(stride), size(size)
{
    if (*status != 0)
        return;
    bitmap = (u64 *)std::malloc(size / 64 * 8);
    if (bitmap.get() == 0) {
        *status = 1;
        return;
    }
    slots = (char *)std::malloc(stride * size);
    if (slots.get() == 0) {
        *status = 1;
        return;
    }
    memset(bitmap.get(), -1, size / 64 * 8);
}

bucket::~bucket()
{
    if (bitmap.get() != 0)
        std::free(bitmap.get());
    if (slots.get() != 0)
        std::free(slots.get());
}

table::~table()
{
    if (buckets != 0) {
        for (int i = 0; i < count; i++)
            buckets[i] = 0;
        std::free(buckets);
    }
    if (available != 0)
        std::free(available);
}

table::table(u64 *status, u64 stride, int shift, int last)
    : stride(stride), available(0), buckets(0), shift(0), count(0)
{
    if (*status != 0)
        return;
    this->shift = shift;
    count = last - shift + 1;
    u64 n = count * sizeof(u64);
    available = (u64 *)std::malloc(n);
    if (available == 0)
        goto fail;
    buckets = (ref<bucket> *)std::malloc(count * sizeof(ref<bucket>));
    if (buckets == 0)
        goto fail;
    memset_stub(available, 0, n);
    for (int i = 0; i < count; i++)
        new (&buckets[i]) ref<bucket>(0);
    {
        u64 size = (u64)1 << this->shift;
        available[0] = size;
        for (int i = 1; i < count; i++) {
            available[i] = size;
            size <<= 1;
        }
    }
    return;
fail:
    *status = 1;
}

bool table::is_available(u64 id) const
{
    int i = 0;
    if ((u64)1 << shift <= id)
        i = 64 - cntlzd(id) - shift;
    bucket *b = buckets[i].get();
    if (b == 0)
        return true;
    return b->is_available(id - bucket_offset(i));
}

bucket *table::find_bucket_internal(u64 *status, int i)
{
    bucket *b = buckets[i].get();
    if (b != 0)
        return b;
    u64 st = 0;
    int n = i == 0 ? shift : i + shift - 1;
    bucket *nb = new (std::nothrow) bucket(&st, stride, (u64)1 << n);
    if (nb == 0) {
        *status = 1;
        return b;
    }
    if (st != 0) {
        *status = st;
        return b;
    }
    spin_lock::lock g(&m_lock);
    b = buckets[i].get();
    if (b != 0)
        g.release();
    else {
        buckets[i] = nb;
        b = nb;
    }
    return b;
}

u64 table::reserve(u64 id)
{
    int i = 0;
    if ((u64)1 << shift <= id)
        i = 64 - cntlzd(id) - shift;
    {
        spin_lock::lock g(&m_lock);
        if (available[i] == 0)
            return 4;
        available[i]--;
    }
    u64 st = 0;
    bucket *b = find_bucket_internal(&st, i);
    if (b != 0) {
        if (!b->reserve(id - bucket_offset(i))) {
            st = 4;
            spin_lock::lock g(&m_lock);
            available[i]++;
        } else
            st = 0;
    }
    return st;
}

u64 table::allocate(u64 *id)
{
    spin_lock::lock g(&m_lock);
    for (int i = 0; i < count; i++) {
        if (available[i] == 0)
            continue;
        available[i]--;
        g.release();
        u64 st = 0;
        bucket *b = find_bucket_internal(&st, i);
        if (b == 0) {
            g.acquire();
            available[i]++;
            return st;
        }
        u64 base = 0;
        if (i != 0)
            base = (u64)1 << (i + shift - 1);
        u64 *bitmap = b->bitmap;
        for (;;) {
            long words = b->size / 64;
            for (long w = 0; w < words; w++) {
                if (bitmap[w] == 0)
                    continue;
                u64 old, t;
                __asm__ volatile("1: ldarx %0,0,%2\n\taddi %1,%0,-1\n\tand %1,%1,%0\n\tstdcx. %1,0,%2\n\tbne- 1b"
                                 : "=&b"(old), "=&r"(t) : "r"(&bitmap[w]) : "cr0", "memory");
                u64 bit = old & -old;
                if (bit != 0) {
                    *id = base + (w * 64 + (int)(63 - cntlzd(bit)));
                    return 0;
                }
                bitmap = b->bitmap;
            }
        }
    }
    return LINEAR_TABLE_FULL;
}

void table::deallocate(u64 id)
{
    int i = 0;
    if ((u64)1 << shift <= id)
        i = 64 - cntlzd(id) - shift;
    buckets[i]->deallocate(id - bucket_offset(i));
    spin_lock::lock g(&m_lock);
    if (++available[i] == bucket_size(i)) {
        buckets[i] = 0;
        g.release();
    }
}

u64 table::find_allocated_slot(u64 from, u64 *id) const
{
    int i = 0;
    u64 base = 0;
    if (from >= (u64)1 << shift) {
        i = 64 - cntlzd(from) - shift;
        base = bucket_offset(i);
    }
    if (count <= i)
        return 3;
    u64 n = from - base;
    for (; i < count; i++, n = 0) {
        if (available[i] >= bucket_size(i))
            continue;
        bucket *b = buckets[i].get();
        if (b == 0)
            continue;
        u64 pos;
        if (b->find_allocated_slot(n, &pos) == 0) {
            *id = bucket_offset(i) + pos;
            return 0;
        }
    }
    return 3;
}
