#include "rsx_driver.h"

extern u32 g_rsx_fuses[];

u64 rsx_fuse_bits(u32 first, u32 last, int reverse)
{
    u32 w = (first >> 6) * 2;
    u64 v = 0;
    for (u32 k = 0; k < 32; k++)
        v = (v << 1) | ((g_rsx_fuses[w] >> k) & 1);
    for (u32 k = 0; k < 32; k++)
        v = (v << 1) | ((g_rsx_fuses[w + 1] >> k) & 1);
    long lo = first & 63;
    long hi = last & 63;
    u32 n = hi - lo + 1;
    u64 field = (long)((1 << n) - 1) & (v >> (63 - hi));
    if (!reverse)
        return field;
    u32 r = 0;
    u32 f = field;
    for (u32 k = 0; k < n; k++)
        r = (r << 1) | ((f >> k) & 1);
    return r;
}
