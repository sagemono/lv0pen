#define SPE_SHADOW_SEGMENT_UNIT
#include "memory_region.h"
#include "event_port.h"
#include "ref.h"
#include "heap.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "spe_segment.h"
#include "unit_static.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define SEGMENT_GOING           0x997997D2B58E3C01UL
#define SEGMENT_NO_ACCESS       0x997997D2B58E3C02UL
#define SEGMENT_READ_ONLY       0x997997D2B58E3C03UL

u64 spe_shadow_segment_destroy(spe_shadow_segment *s)
{
    region_guard g(s);
    while (__builtin_expect(s->m_done < s->m_end, 1)) {
        g.release();
        s->settle(s->m_end);
        g.acquire();
    }
    u64 r = s->release_by(&g);
    free_pages(s->m_pool, s->m_pages, s->m_shift);
    s->m_pages = 0;
    return r;
}

spe_shadow_segment *spe_shadow_segment_create(int shift, lpar *p)
{
    u64 status = 0;
    spe_shadow_segment *s = new (std::nothrow) spe_shadow_segment(&status, p, shift);
    if (__builtin_expect((s == 0) | (status != 0), 0))
        return 0;
    return s;
}

u64 spe_shadow_segment::real_address(lpar *p, u64 address, u64 *real)
{
    if (__builtin_expect(!accessible(p), 0))
        return SEGMENT_GOING;
    *real = m_pages + address;
    return 0;
}

u32 spe_shadow_segment::rights(lpar *p, u64)
{
    u64 gone = !accessible(p);
    bool no_rights = gone != 0;
    return !no_rights;
}

u64 spe_shadow_segment::query(lpar *p, u64 address, int access, bool write, u64 *real)
{
    if (__builtin_expect(!accessible(p), 0))
        return SEGMENT_GOING;
    if (__builtin_expect(m_shift < access, 0))
        return SEGMENT_NO_ACCESS;
    if (__builtin_expect(write == 0, 0))
        return SEGMENT_READ_ONLY;
    *real = m_pages + address;
    return 0;
}
