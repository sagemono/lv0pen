#include "rsx_driver.h"

#define RSX_FILE "device/events.cc"

extern const u32 g_rsx_dump_regs[5];

#define R(o) (rsx_eieio(), *(volatile u32 *)(regs + (o)))

rsx_event_sink::rsx_event_sink()
{
}

rsx_event_sink::~rsx_event_sink()
{
}

void rsx_event_sink::dump_fifo(rsx_context *c, u32 a, u32 b, u32 d, u32 e, u32 f, u32 g, u32 h,
                               u32 i, u32 j)
{
    u32 *info = (u32 *)c->m_info;
    info[1221] = j;
    info[1213] = a;
    info[1214] = b;
    info[1215] = d;
    info[1216] = e;
    info[1217] = f;
    info[1218] = g;
    info[1219] = h;
    info[1220] = i;
    char *regs = g_rsx_regs.base;
    info[1212] = R(0x3204) & 0x1FF;
    info[1222] = R(0x3240);
    info[1223] = R(0x3244);
    info[1224] = R(0x324C);
    info[1225] = R(0x32A4);
    info[2254] = R(0x32A8);
    info[2255] = R(0x32AC);
    info[1226] = R(0x3228);
    info[1227] = (R(0x3210) >> 2) & 0x1FF;
    info[1228] = (R(0x3270) >> 2) & 0x1FF;
    info[1229] = R(0x3248);
    for (u32 k = 0; k < 512; k++) {
        info[1230 + k] = R(0x90000 + 8 * k);
        info[1742 + k] = R(0x90004 + 8 * k);
    }
    u32 *t = info + 790;
    for (u32 k = 0; k < 15; k++, t += 6) {
        t[0] = R(0x100600 + 16 * k);
        t[1] = R(0x100604 + 16 * k);
        t[2] = R(0x100608 + 16 * k);
        t[3] = R(0x10060C + 16 * k);
        t[4] = R(0x100700 + 4 * k);
    }
    info[886] = R(0x400600);
    for (u32 k = 0; k < 8; k++) {
        u32 *z = info + 893 + 11 * k;
        z[0] = R(0x400620 + 28 * k);
        z[1] = R(0x400624 + 28 * k);
        z[2] = R(0x400628 + 28 * k);
        z[3] = R(0x40062C + 28 * k);
        z[4] = R(0x400630 + 28 * k);
        z[5] = R(0x400634 + 28 * k);
        z[6] = R(0x400638 + 28 * k);
    }
    u32 *s = info + 2258;
    for (u32 k = 0; k < 5; k++) {
        u32 r = g_rsx_dump_regs[k];
        s[k] = *(volatile u32 *)(regs + 4 * r + 0x400840);
        s[k + 8] = *(volatile u32 *)(regs + 4 * r + 0x400860);
        s[k + 16] = *(volatile u32 *)(regs + 4 * r + 0x400880);
        s[k + 24] = *(volatile u32 *)(regs + 4 * r + 0x4008A0);
    }
    char *gr = regs + 0x400000;
    s[32] = R(0x400000 + 4 * 457);
    s[33] = R(0x400000 + 4 * 453);
    s[35] = R(0x400000 + 4 * 1631);
    s[34] = R(0x400000 + 4 * 1784);
    s[36] = R(0x400000 + 4 * 1619);
    s[37] = R(0x400000 + 4 * 1620);
    s[38] = R(0x400000 + 4 * 1621);
    s[39] = R(0x400000 + 4 * 1622);
    s[40] = R(0x400000 + 4 * 1645);
    s[41] = R(0x400000 + 4 * 1646);
    s[42] = R(0x400000 + 4 * 452);
    s[43] = R(0x400000 + 4 * 1671);
    s[44] = R(0x400000 + 4 * 1672);
    s[45] = R(0x400000 + 4 * 1636);
    s[46] = R(0x400000 + 4 * 1647);
    s[47] = R(0x400000 + 4 * 1666);
    s[48] = R(0x400000 + 4 * 1764);
    s[50] = R(0x400000 + 4 * 1675);
    s[51] = R(0x400000 + 4 * 1676);
    s[52] = R(0x400000 + 4 * 1677);
    s[53] = R(0x400000 + 4 * 1678);
    s[451] = R(0x400000 + 4 * 515);
    s[452] = R(0x400000 + 4 * 516);
    s[453] = R(0x400000 + 4 * 67);
    s[454] = R(0x400000 + 4 * 68);
    s[455] = R(0x400000 + 4 * 449);
    s[456] = R(0x400000 + 4 * 450);
    s[457] = R(0x400000 + 4 * 451);
    rsx_eieio();
    s[458] = ~0U;
    rsx_eieio();
    s[459] = ~0U;
    rsx_eieio();
    s[460] = ~0U;
    volatile u32 *v = (volatile u32 *)(gr + 4 * 1744);
    for (u32 k = 0; k < 16; k++, v++) {
        u32 *o = (u32 *)((char *)s + 76 * k + 232);
        o[0] = v[0];
        o[1] = v[48];
        o[6] = v[64];
        o[7] = v[80];
        o[2] = v[96];
        o[3] = v[112];
        o[4] = v[176];
        o[5] = v[128];
        o[8] = v[144];
        o[9] = v[160];
        o[10] = v[-176];
        o[11] = v[-160];
        o[12] = v[-96];
    }
    s[55] = R(0x400000 + 4 * 1616);
    s[56] = R(0x400000 + 4 * 1618);
    s[57] = R(0x400000 + 4 * 1617);
    s[411] = R(0x400000 + 4 * 525) >> 31;
    s[412] = R(0x400000 + 4 * 1624);
    s[413] = R(0x400000 + 4 * 1732);
    s[414] = R(0x400000 + 4 * 1736);
    s[415] = R(0x400000 + 4 * 1737);
    s[416] = R(0x400000 + 4 * 1771);
    s[417] = R(0x400000 + 4 * 1772);
    s[418] = R(0x400000 + 4 * 1773);
    for (u32 k = 0; k < 8; k++) {
        s[419 + k] = R(0x400000 + 4 * 7500 + 16 * k);
        s[427 + k] = R(0x400004 + 4 * 7500 + 16 * k);
    }
    s[54] = R(0x400000 + 4 * 983);
}

void rsx_event_sink::dump_graph(u32 *info)
{
    rsx_wr32(0x400000 + 4 * 205, 0);
    rsx_wr32(0x400000 + 4 * 481, 0);
    rsx_wr32(0x400000 + 4 * 196, rsx_rd32(0x400000 + 4 * 196) | 0x40);
    rsx_wr32(0x400000 + 4 * 204, rsx_rd32(0x400000 + 4 * 204) & 0xFF000000);
    rsx_wr32(0x400000 + 4 * 204, rsx_rd32(0x400000 + 4 * 204) | 0x1000000);
    rsx_wr32(0x400000 + 4 * 193, rsx_rd32(0x400000 + 4 * 193) | 1);
    rsx_priority_low();
    for (u32 n = 0; n < 1000001; n++)
        if ((rsx_rd32(0x400000 + 4 * 192) & 1) == 0)
            break;
    rsx_priority_medium();
    u32 *ram = (u32 *)g_rsx_ramin.base;
    u32 *dump = info + 1212;
    u32 *d = dump + 1408;
    d[0] = ram[2312];
    d[1] = ram[2316];
    for (u32 k = 0; k < 16; k++) {
        d[2 + k] = ram[2336 + 2 * k];
        d[18 + k] = ram[2368 + 2 * k];
    }
    d[34] = ram[633];
    d[35] = ram[636];
    d[36] = ram[635];
    d[37] = (ram[644] & 0x20) != 0;
    d[38] = (ram[629] & 0x10000000) != 0;
    d[39] = rsx_rd32(0x400000 + 4 * 1721);
    d[40] = rsx_rd32(0x400000 + 4 * 1722);
    d[41] = rsx_rd32(0x400000 + 4 * 1741);
    d[42] = rsx_rd32(0x400000 + 4 * 1742);
    d[43] = rsx_rd32(0x400000 + 4 * 1758);
    d[44] = rsx_rd32(0x400000 + 4 * 1759);
    for (u32 k = 0; k < 4; k++) {
        u32 *o = (u32 *)((char *)dump + 6048 + 48 * (u64)k) + 3;
        u32 *r = ram + 572 + k;
        o[0] = r[0];
        o[1] = r[4];
        o[2] = r[8];
        o[3] = r[12];
        o[4] = r[16];
        o[5] = r[20];
        o[6] = r[24];
        o[7] = r[28];
    }
}

void rsx_event_sink::post(int kind, u32 channel, u32 a, u32 b, u32 c, u32 d)
{
    u32 x = rsx_rd32(0x400100);
    u32 y = rsx_rd32(0x400108);
    u32 z = rsx_rd32(0x88100);
    rsx_get_device()->m_fifo->pause();
    rsx_wr32(0x88140, 0);
    rsx_wr32(0x2140, 0);
    rsx_wr32(0x40013C, 0);
    rsx_wr32(0x140, 0);
    for (u32 n = 0; n < 16; n++) {
        rsx_context *ctx = rsx_context_get(n);
        if (ctx) {
            dump_fifo(ctx, kind, a, b, c, d, z, channel, x, y);
            dump_graph((u32 *)ctx->m_info);
        }
    }
    rsx_contexts_post(2, 255);
}
