#include "rsx_driver.h"

struct rsx_chip_id {
    u32 pad0;
    u32 revision;
};
extern rsx_chip_id g_rsx_chip_id;
extern u64 g_rsx_chip_name;

extern u64 g_rsx_chip_364108;
extern u64 g_rsx_chip_364110;
extern u64 g_rsx_chip_364120;
extern u64 g_rsx_chip_364128;
extern u64 g_rsx_chip_364130;
extern u64 g_rsx_chip_364138;
extern u64 g_rsx_chip_364140;
extern u64 g_rsx_chip_364148;
extern u64 g_rsx_chip_364150;
extern u64 g_rsx_chip_364158;
extern u64 g_rsx_chip_364160;
extern u64 g_rsx_chip_364168;
extern u64 g_rsx_chip_364170;
extern u64 g_rsx_chip_364178;
extern u64 g_rsx_chip_364180;
extern u64 g_rsx_chip_364188;
extern u64 g_rsx_chip_364190;
extern u64 g_rsx_chip_364198;

u32 rsx_chip_revision()
{
    return g_rsx_chip_id.revision;
}

void rsx_chip_info(u64 *p0, u64 *p1, char *p2, u64 *p3, u64 *p4, u64 *p5, u64 *p6, u64 *p7, u64 *p8, u64 *p9, u64 *p10, u64 *p11, u64 *p12, u64 *p13, u64 *p14, u64 *p15, u64 *p16, u64 *p17, u64 *p18)
{
    if (p0 != 0)
        *p0 = g_rsx_chip_364108;
    if (p1 != 0)
        *p1 = g_rsx_chip_364110;
    if (p2 != 0) {
        u64 name = g_rsx_chip_name;
        for (long i = 0, s = 48; i < 9; i++, s -= 6)
            p2[i] = ((name >> s) & 0x3F) + 32;
        p2[9] = 0;
    }
    if (p3 != 0)
        *p3 = g_rsx_chip_364120;
    if (p4 != 0)
        *p4 = g_rsx_chip_364128;
    if (p5 != 0)
        *p5 = g_rsx_chip_364130;
    if (p6 != 0)
        *p6 = g_rsx_chip_364138;
    if (p7 != 0)
        *p7 = g_rsx_chip_364140;
    if (p8 != 0)
        *p8 = g_rsx_chip_364148;
    if (p9 != 0)
        *p9 = g_rsx_chip_364150;
    if (p10 != 0)
        *p10 = g_rsx_chip_364158;
    if (p11 != 0)
        *p11 = g_rsx_chip_364160;
    if (p12 != 0)
        *p12 = g_rsx_chip_364170;
    if (p13 != 0)
        *p13 = g_rsx_chip_364168;
    if (p14 != 0)
        *p14 = g_rsx_chip_364178;
    if (p15 != 0)
        *p15 = g_rsx_chip_364180;
    if (p16 != 0)
        *p16 = g_rsx_chip_364188;
    if (p17 != 0)
        *p17 = g_rsx_chip_364190;
    if (p18 != 0)
        *p18 = g_rsx_chip_364198;
}
