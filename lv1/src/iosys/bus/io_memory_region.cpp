#include "memory_region.h"
#include "addr_pair.h"
#include "event_port.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define IO_REGION_CLASS ((char *)"0")

class io_memory_region : public memory_region {
public:
    char pad_a0[0xA8 - sizeof(memory_region)];
    u64 m_io;

    io_memory_region(u64 *status, lpar *owner, u64 key, u64 size, int shift, u64 io)
        : memory_region(status, owner, (u64)IO_REGION_CLASS, key, size, shift,
                        0x8000000000000000UL)
    {
        m_io = io;
    }
    ~io_memory_region() { }
    bool accessible(lpar *p);
    u32 rights(lpar *p, u64 offset);
    u64 query(lpar *p, u64 offset, int shift, bool write, u64 *real);
    u64 real_address(lpar *p, u64 offset, u64 *real);
};

static inline lpar *find_lpar(u64 id)
{
    return (lpar *)table_get(g_partition_table, id);
}

static inline char *region_class(memory_region *r)
{
    return r->m_class_name;
}

bool io_memory_region::accessible(lpar *p)
{
    return !m_dying;
}

u64 io_memory_region::real_address(lpar *p, u64 offset, u64 *real)
{
    *real = m_io + offset;
    return 0;
}

u64 io_memory_region::query(lpar *p, u64 offset, int shift, bool write, u64 *real)
{
    if (!accessible(p))
        return 0x997997D2B58E3C01UL;
    if (m_page_shift >= shift) {
        *real = m_io + offset;
        return 0;
    }
    return 0x997997D2B58E3C02UL;
}

u32 io_memory_region::rights(lpar *p, u64 offset)
{
    return 3;
}

int lpar_unmap(u64 lpar_id, u64 ea)
{
    lpar *l = find_lpar(lpar_id);
    if (l == 0)
        return -6;
    memory_region *r = segments_of(l)->get(ea, false);
    if (r == 0)
        return -6;
    if (region_class(r) != IO_REGION_CLASS)
        return -8;
    region_guard g(r);
    while (r->m_done < r->m_end) {
        g.release();
        r->settle(r->m_end);
        g.acquire();
    }
    long t = r->release_by(&g);
    if (t == 7 || t == (long)0x997997D2B58E3C01UL) {
        g.release();
        return -6;
    }
    return t != 0 ? -0x8000 : 0;
}

int lpar_map(u64 lpar_id, u64 io, u64 shift, u64 size, u64 *ea, u32 *status)
{
    lpar *l = find_lpar(lpar_id);
    if (l == 0) {
        *status = 3;
        return -6;
    }
    if (shift - 12 > 16) {
        *status = 5;
        return -17;
    }
    if (size & ((1UL << shift) - 1)) {
        *status = 4;
        return -17;
    }
    u64 st = 0;
    io_memory_region *m = (io_memory_region *)operator new(sizeof(io_memory_region), std::nothrow);
    if (m != 0) {
        u64 key = segments_of(l)->allocate(&st, size, (int)shift, 0, false);
        new (m) io_memory_region(&st, l, key, size, shift, io);
        if (st != 1) {
            if (st == 0) {
                segments_of(l)->set(m->m_key, m);
                *ea = m->m_key;
                *status = 0;
                return 0;
            }
            if (st != 0x62F67B35EFA59C01UL) {
                *status = 0;
                return -32768;
            }
        }
    }
    *status = 0;
    return -2;
}
