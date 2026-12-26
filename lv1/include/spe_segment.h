#ifndef LV1_SPE_SEGMENT_H
#define LV1_SPE_SEGMENT_H

#include "memory_region.h"
#include "ref.h"
#include "heap.h"
#include "spe_hw.h"
#include "cellos_std.h"

class logical_spe;

extern char g_spe_ls_segment_kind[];
extern char g_spe_shadow_segment_kind[];

class spe_ls_segment : public memory_region {
public:
    int m_access;
    spe_hw *m_hw;

    spe_ls_segment(u64 *status, lpar *p)
        : memory_region(status, p, g_spe_ls_segment_kind,
                  segments_of(p)->allocate(status, 0x80000, 12, 0, false), 0x80000, 12,
                  0xA000000000000000UL)
    {
        m_hw = 0;
        m_access = 16;
    }
    ~spe_ls_segment() { }

    virtual bool accessible(lpar *) { return !m_dying; }
    virtual u64 query(lpar *p, u64 address, int access, bool write, u64 *real);
    virtual u32 rights(lpar *p, u64 address);
    virtual u64 real_address(lpar *p, u64 address, u64 *real);
};

class spe_shadow_segment : public memory_region {
public:
    u64 m_pages;
    stockpile *m_pool;
    int m_shift;

    spe_shadow_segment(u64 *status, lpar *p, int shift)
        : memory_region(status, p, g_spe_shadow_segment_kind,
                  segments_of(p)->allocate(status, 1UL << shift, shift, 0, false), 1UL << shift,
                  shift, 0xA000000000000000UL)
    {
        u64 pages = (u64)allocate_pages(t_page_pool, shift);
        m_shift = shift;
        m_pages = pages;
        m_pool = t_page_pool;
#ifdef SPE_SHADOW_SEGMENT_UNIT
        if (__builtin_expect((*status != 0) | (pages == 0), 0))
#else
        if (*status != 0 || pages == 0)
#endif
            *status = 1;
    }
    ~spe_shadow_segment()
    {
#ifdef SPE_SHADOW_SEGMENT_UNIT
        if (__builtin_expect(m_pages != 0, 1))
#else
        if (m_pages != 0)
#endif
            free_pages(m_pool, m_pages, m_shift);
    }

    virtual bool accessible(lpar *) { return !m_dying; }
    virtual u64 query(lpar *p, u64 address, int access, bool write, u64 *real);
    virtual u32 rights(lpar *p, u64 address);
    virtual u64 real_address(lpar *p, u64 address, u64 *real);
};

spe_ls_segment *spe_ls_segment_create(lpar *p, logical_spe *s, int flags);
void spe_segment_set_access(spe_ls_segment *s, int access, spe_hw *hw);
u64 spe_ls_segment_destroy(spe_ls_segment *s);
u64 spe_shadow_segment_destroy(spe_shadow_segment *s);
spe_shadow_segment *spe_shadow_segment_create(int shift, lpar *p);

#endif
