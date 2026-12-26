#include "memory_region.h"
#include "event_port.h"
#include "addr_pair.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

extern char g_real_segment_kind[];

class real_segment : public memory_region {
public:
    real_segment(u64 *status, lpar *p);
    ~real_segment();
    bool accessible(lpar *p);
    u64 query(lpar *p, u64 address, int access, bool write, u64 *real);
    u32 rights(lpar *p, u64 offset);
    u64 real_address(lpar *p, u64 address, u64 *real);
};

bool real_segment::accessible(lpar *)
{
    return !m_dying;
}

u64 real_segment::query(lpar *, u64 address, int, bool, u64 *real)
{
    *real = address;
    return 0;
}

u32 real_segment::rights(lpar *, u64 offset)
{
    return offset < m_size ? 3 : 0;
}

u64 real_segment::real_address(lpar *, u64 address, u64 *real)
{
    *real = address;
    return 0;
}

real_segment::~real_segment()
{
}

real_segment::real_segment(u64 *status, lpar *p)
    : memory_region(status, p, g_real_segment_kind,
              segments_of(p)->allocate(status, 1UL << 42, 42, 0, true),
              1UL << 42, 42, 0xC000000000000000UL)
{
}
