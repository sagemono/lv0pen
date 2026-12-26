#ifndef LV1_HTAB_SEGMENT_H
#define LV1_HTAB_SEGMENT_H

#include "memory_region.h"
#include "vas.h"

extern char g_htab_segment_kind[];

class htab_segment : public memory_region {
public:
    atomic_pointer<vas> m_region;

    htab_segment(u64 *status, lpar *p, vas *r)
        : memory_region(status, p, g_htab_segment_kind,
                  segments_of(p)->allocate(status, 1UL << r->m_htab_order, r->m_htab_order, 0, false),
                  1UL << r->m_htab_order, r->m_htab_order, 0xC000000000000000UL)
    {
        r->add_ref();
        m_region = r;
    }
    virtual ~htab_segment();
    bool accessible(lpar *p);
    u64 query(lpar *p, u64 address, int access, bool write, u64 *real);
    u32 rights(lpar *p, u64 offset);
    u64 real_address(lpar *p, u64 address, u64 *real);
    void stopped();
};

#endif
