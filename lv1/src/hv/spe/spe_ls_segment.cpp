#include "memory_region.h"
#include "event_port.h"
#include "ref.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "spe_segment.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define SEGMENT_GOING           0x997997D2B58E3C01UL
#define SEGMENT_NO_ACCESS       0x997997D2B58E3C02UL
#define SEGMENT_READ_ONLY       0x997997D2B58E3C03UL

static inline void relock_segment(spin_lock *l, u64 msr)
{
retry:
    if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
        __asm__ volatile("mr 1,1");
        while (__builtin_expect(l->m_word != 0, 0))
            ;
        __asm__ volatile("mr 2,2");
        goto retry;
    }
}
static inline u64 lock_segment(spin_lock *l)
{
    register u64 msr __asm__("r0");
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    u64 saved = msr;
    relock_segment(l, saved);
    return saved;
}
static inline void unlock_segment(spin_lock *l, u64 msr)
{
    __asm__ volatile("lwsync" ::: "memory");
    l->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
}

spe_ls_segment *spe_ls_segment_create(lpar *p, logical_spe *, int)
{
    u64 status = 0;
    spe_ls_segment *s = new (std::nothrow) spe_ls_segment(&status, p);
    if ((s == 0) | (status != 0))
        return 0;
    return s;
}

u64 spe_ls_segment::real_address(lpar *p, u64 address, u64 *real)
{
    if (__builtin_expect(!accessible(p), 0))
        return SEGMENT_GOING;
    if (__builtin_expect(address > 0x7FFFF || m_access == 16, 0))
        return SEGMENT_READ_ONLY;
    *real = address + (u64)m_hw->m_ps;
    return 0;
}

u32 spe_ls_segment::rights(lpar *p, u64 address)
{
    int r;
    bool beyond = __builtin_expect(address > 0x7FFFF, 1);
    if (!accessible(p) || (r = 3, beyond) || __builtin_expect(m_access == 16, 0))
        r = 0;
    return r & 3;
}

void spe_segment_set_access(spe_ls_segment *s, int access, spe_hw *hw)
{
    u64 msr = lock_segment(&s->m_lock);
    long started;
    while (s->m_done < (started = s->m_end)) {
        unlock_segment(&s->m_lock, msr);
        s->settle(s->m_end);
        relock_segment(&s->m_lock, msr);
    }
    if (__builtin_expect(s->m_access == access, 0)) {
        unlock_segment(&s->m_lock, msr);
    } else if (s->m_access == 16) {
        s->m_access = access;
        s->m_hw = hw;
        unlock_segment(&s->m_lock, msr);
    } else {
        s->m_hw = hw;
        s->m_access = access;
        s->m_changes++;
        s->m_end = started + 1;
        unlock_segment(&s->m_lock, msr);
        s->settle(started + 1);
    }
}

u64 spe_ls_segment::query(lpar *p, u64 address, int access, bool, u64 *real)
{
    if (__builtin_expect(!accessible(p), 0))
        return SEGMENT_GOING;
    if (__builtin_expect(address > 0x7FFFF || m_access == 16, 0))
        return SEGMENT_READ_ONLY;
    if (__builtin_expect(access > 16, 0))
        return SEGMENT_NO_ACCESS;
    *real = address + (u64)m_hw->m_ps;
    return 0;
}

u64 spe_ls_segment_destroy(spe_ls_segment *s)
{
    region_guard g(s);
    while (__builtin_expect(s->m_done < s->m_end, 1)) {
        g.release();
        s->settle(s->m_end);
        g.acquire();
    }
    s->m_access = 16;
    s->m_hw = 0;
    return s->release_by(&g);
}
