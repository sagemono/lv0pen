#include "rsx_driver.h"

extern const u32 rsx_pm_counter_regs[64];
extern volatile u32 g_rsx_pm_lock;

static inline bool pm_try_lock()
{
    u32 old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(&g_rsx_pm_lock), "r"(0), "r"(1) : "cr0", "memory");
    return old == 0;
}

static inline void pm_unlock()
{
    u32 old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tstwcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(&g_rsx_pm_lock), "r"(0) : "cr0", "memory");
}

static inline u64 mftb()
{
    u64 tb;
    __asm__ volatile("mftb %0" : "=r"(tb));
    return tb;
}

static inline bool pm_latched(u64 r)
{
    for (int n = 6; n != 0; n--)
        if ((rsx_rd32(r) & 0x3000000) != 0)
            return true;
    return false;
}

static inline bool pm_released(u64 r)
{
    for (int n = 6; n != 0; n--)
        if ((rsx_rd32(r) & 0x3000000) == 0)
            return true;
    return false;
}

long read_pm_counters(u64 select, u32 *values)
{
    if (g_rsx_device_id == 255)
        return 0xFFFFFFF5L;
retry:
    if (__builtin_expect(!pm_try_lock(), 0)) {
        rsx_priority_low();
        while (__builtin_expect(g_rsx_pm_lock != 0, 0))
            ;
        rsx_priority_medium();
        goto retry;
    }
    u64 start = mftb();
    bool latch = (select & 0x00FFFFFFFFFFFF00UL) != 0;
    if (latch) {
        rsx_wr32(0x400084, rsx_rd32(0x400084) | 0x20);
        u64 r = 0xA7C0;
        for (int s = 8; s <= 48; s += 8, r += 4) {
            if (((select >> s) & 0xFF) == 0)
                continue;
            if (!pm_latched(r)) {
                pm_unlock();
                return 0xFFFFFFF7L;
            }
        }
    }
    u64 bits = select & ~0x80UL;
    u32 i = 0;
    u32 last;
    bool more;
    char *regs = g_rsx_regs.base;
    u64 low;
    goto next;
    do {
        values[last] = *(u32 *)(regs + rsx_pm_counter_regs[63 - __builtin_clzl(low)]);
    next:
        last = i;
        low = bits & -bits;
        i++;
        more = bits != 0;
        bits &= bits - 1;
    } while (__builtin_expect(more, 1));
    if (latch) {
        u64 r = 0xA7C0;
        for (int s = 8; s <= 48; s += 8, r += 4) {
            if (((select >> s) & 0xFF) == 0)
                continue;
            rsx_wr32(r + 32, rsx_rd32(r + 32) | 1);
            if (!pm_released(r)) {
                pm_unlock();
                return 0xFFFFFFF7L;
            }
        }
    }
    u64 end = mftb();
    if (__builtin_expect(select & 0x80, 0))
        values[last] = end - start;
    pm_unlock();
    return 0;
}
