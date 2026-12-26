#include "memory_region.h"
#include "htab_segment.h"
#include "vas.h"
#include "event_port.h"
#include "ref.h"
#include "hvcall.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define SEGMENT_GOING           0x997997D2B58E3C01UL
#define SEGMENT_NO_ACCESS       0x997997D2B58E3C02UL
#define SEGMENT_READ_ONLY       0x997997D2B58E3C03UL

void lv1_map_htab(hvcall_frame *f);
void lv1_unmap_htab(hvcall_frame *f);

static hvcall_entry s_htab_hvcalls[] = {
    { 122, lv1_map_htab },
    { 123, lv1_unmap_htab },
};

void register_htab_hvcalls()
{
    register_hvcalls(2, s_htab_hvcalls);
}

void htab_segment::stopped()
{
    region_guard g(this);
    while (m_done < m_end) {
        g.release();
        settle(m_end);
        g.acquire();
    }
    vas *r = swap_pointer(&m_region.m_ptr, (vas *)0);
    if (r != 0)
        r->release();
    destroy(&g);
}

u64 htab_segment::query(lpar *p, u64 address, int access, bool write, u64 *real)
{
    u64 rc;
    if (__builtin_expect(!accessible(p), 0))
        rc = SEGMENT_GOING;
    else if (__builtin_expect(m_page_shift < access, 0))
        rc = SEGMENT_NO_ACCESS;
    else if (__builtin_expect(write == 0, 0))
        rc = SEGMENT_READ_ONLY;
    else {
        *real = m_region.get()->m_space->m_htab + address;
        rc = 0;
    }
    return rc;
}

u32 htab_segment::rights(lpar *, u64)
{
    u64 zeros = __builtin_clzl((u64)m_region.get());
    return (u32)(zeros / 64) ^ 1;
}

bool htab_segment::accessible(lpar *)
{
    if (m_dying)
        return false;
    return m_region.get() != 0;
}

u64 htab_segment::real_address(lpar *, u64 address, u64 *real)
{
    vas *r = m_region.get();
    if (r == 0)
        return SEGMENT_GOING;
    *real = r->m_space->m_htab + address;
    return 0;
}

htab_segment::~htab_segment()
{
    if (m_region.get() != 0)
        m_region.get()->release();
}
