#ifndef LV1_TABLE_H
#define LV1_TABLE_H

#include "hvcall.h"
#include "ref.h"

static inline u64 compare_and_swap(u64 *p, u64 o, u64 n)
{
    u64 v;
    __asm__ volatile("1: ldarx %0,0,%1\n"
                     "\tcmpd %0,%2\n"
                     "\tbne- 2f\n"
                     "\tstdcx. %3,0,%1\n"
                     "\tbne- 1b\n"
                     "2:"
                     : "=&r"(v) : "r"(p), "r"(o), "r"(n) : "cr0", "memory");
    return v;
}

struct table_node : auto_release_object {
    u64 next;
    unsigned int so_key;
    unsigned int pad3c;
    u64 entry[1];
};

struct table_bucket;

struct table_pos {
    u64 *link;
    u64 node;

    table_pos &operator=(const table_pos &p)
    {
        link = p.link;
        node = p.node;
        return *this;
    }

    int next();
};

class table_base {
public:
    table_base();
    virtual ~table_base();

    table_bucket *bucket(unsigned int hash, int create);
    table_pos seek(table_bucket *b, unsigned int so_key);

    char pad8[8];
    u64 status;
    char pad18[0xf8];
};

static inline unsigned int reverse_bits(unsigned int x)
{
    x = (x & 0x55555555) << 1 | (x & 0xaaaaaaaa) >> 1;
    x = (x & 0x33333333) << 2 | (x & 0xcccccccc) >> 2;
    x = (x & 0x0f0f0f0f) << 4 | (x & 0xf0f0f0f0) >> 4;
    unsigned int r;
    __asm__("rotlwi %0,%1,8\n\trlwimi %0,%1,24,0,7\n\trlwimi %0,%1,24,16,23" : "=&r"(r) : "r"(x));
    return r;
}

#endif
