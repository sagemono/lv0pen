#include "rsx_driver.h"
#include "console.h"
#include "loader_param.h"
#include "cellos_std.h"
#include "heap.h"
#include "io_space.h"

#define RSX_FILE "post/post_rsx28.cc"

#define RSXREG(off)     (*(volatile u32 *)(0x28000000000UL + (off)))
#define RSXREG8(off)    (*(volatile u8 *)(0x28000000000UL + (off)))

static inline void eieio()
{
    __asm__ volatile("eieio");
}

static inline u32 __ROL4__(u32 v, int n)
{
    return v << n | v >> (32 - n);
}

static inline u32 __ROR4__(u32 v, int n)
{
    return v >> n | v << (32 - n);
}

#define LODWORD(x)      (*((u32 *)&(x) + 1))
#define HIDWORD(x)      (*(u32 *)&(x))
#define LOBYTE(x)       (*((u8 *)&(x) + sizeof(x) - 1))
#define HIWORD(x)       ((u16)((u32)(x) >> 16))
#define WORD1(x)        ((u16)((x) >> 16))
#define __PAIR64__(h, l) (((u64)(u32)(h) << 32) | (u32)(l))

static inline int abs32(int v)
{
    return v < 0 ? -v : v;
}

extern u32 g_rsx_fuses[];

extern char g_3290e8[];
extern char g_35c1ec[];
extern char g_35c1f0[];
extern char g_35c1f4[];
extern char g_35c1f8[];
extern char g_35c1fc[];
extern char g_35c200[];
extern char g_35c204[];
extern char g_35c208[];
extern char g_35c20c[];
extern char g_35c210[];
extern char g_35c214[];
extern char g_35c218[];
extern char g_35c21c[];
extern char g_35c224[];
extern char g_35c228[];
extern char g_35c22c[];
extern char g_35c238[];
extern char g_35c260[];
extern char g_35c3d4[];
extern char g_35c3d8[];
extern char g_35c3dc[];
extern char g_35c3e0[];
extern char g_35c3e4[];
extern char g_35c3e8[];
extern char g_35c3ec[];
extern char g_35c3f0[];
extern char g_35c3f4[];
extern char g_35c3f8[];
extern char g_35c3fc[];
extern char g_35c400[];
extern char g_35c404[];
extern char g_3641a8[];
extern char g_3641d0[];
extern char g_3642d0[];
extern char g_3644d0[];
extern char g_3644d4[];
extern char g_3644d8[];
extern char g_3644dc[];
extern char g_3644e0[];
extern char g_3644e4[];
extern char g_3648d0[];
extern char g_364904[];
extern char g_36650c[];
extern char g_368114[];
extern char g_368144[];
extern char g_3bc498[];
extern char g_3bc980[];
extern char g_3bc988[];
extern char g_3bd3d0[];
extern char g_3bd450[];
extern char g_3bd7e0[];
extern char g_3bdbf0[];

static inline u32 reg_rd(u32 off)
{
    eieio();
    return RSXREG(off);
}

static inline void reg_wr(u32 off, u32 v)
{
    eieio();
    RSXREG(off) = v;
    eieio();
}

struct rsx28_pll_limits {
    u32 m_0;
    u32 m_min_vco;
    u32 m_max_vco;
    u32 m_12;
    u32 m_16;
    u32 m_min_in;
    u32 m_24;
    u32 m_max_in;
    u32 m_32;
    u32 m_min_m;
    u32 m_max_m;
    u32 m_min_n;
    u32 m_max_n;
    u32 m_52[4];
    u32 m_min_p;
    u32 m_max_p;
};

struct rsx28_clocks {
    rsx28_pll_limits m_limits[11];
    u32 pad836[9];
    u32 m_ref[4];
};

struct rsx28_pll {
    u32 m_id;
    u32 m_kind;
    u32 m_8;
    u32 m_freq;
    u32 m_16[4];
    u8 m_flags;
    u8 m_33;
    u8 m_exact;
    u8 m_35;
    u32 m_m;
    u32 m_n;
    u32 m_p;
};

#define PLL_FIXED       0x20
#define PLL_ALLOWED     0x40

u32 rsx28_pll_calc(rsx28_clocks *c, rsx28_pll *pll)
{
    u8 flags = pll->m_flags;
    bool exact = false;
    if (flags != 0)
        exact = pll->m_exact != 0;
    u32 id = pll->m_id;
    u32 clk = pll->m_freq * 10;
    rsx28_pll_limits *l = &c->m_limits[pll->m_kind];
    u32 max_p = l->m_max_p;
    u32 min_vco = l->m_min_vco;
    u32 max_vco = l->m_max_vco;
    u32 min_in = l->m_min_in;
    u32 max_in = l->m_max_in;
    u32 min_m = l->m_min_m;
    u32 max_m = l->m_max_m;
    u32 min_n = l->m_min_n;
    u32 max_n = l->m_max_n;
    u32 ref;
    switch (id) {
    case 5:
        ref = c->m_ref[0];
        break;
    case 8:
        ref = c->m_ref[1];
        break;
    case 9:
        ref = c->m_ref[2];
        break;
    default:
        ref = c->m_ref[3];
        break;
    }
    u32 min_p = c->m_limits[id].m_min_p;
    u32 vco = clk << min_p;
    vco += vco / 200;
    if (max_vco < vco)
        max_vco = vco;

    u32 lo = min_p;
    u32 hi = min_p;
    if (max_p > min_p) {
        u32 margin = max_vco / 200;
        u32 x = ((max_vco - margin) >> 1) >> min_p;
        for (lo = min_p; lo < max_p && clk <= x; lo++)
            x >>= 1;
        x = ((margin + max_vco) >> 1) >> min_p;
        for (hi = min_p; hi < max_p && clk <= x; hi++)
            x >>= 1;
    }

    u32 best_m = 13;
    u32 best_n = 255;
    u32 best_p = 0;
    u32 best = ~0U;
    if (flags & PLL_FIXED) {
        if (!(flags & PLL_ALLOWED))
            return 0;
        lo = hi = pll->m_p;
        min_m = max_m = pll->m_m;
    }
    for (u32 p = lo; p <= hi; p++) {
        u32 clkp = clk << p;
        for (u32 m = min_m; m <= max_m; m++) {
            u32 in = ref / m;
            if (in < min_in)
                break;
            if (in > max_in)
                continue;
            u32 n0, n1;
            if ((flags & (PLL_FIXED | PLL_ALLOWED)) == (PLL_FIXED | PLL_ALLOWED)) {
                n0 = n1 = pll->m_n;
            } else {
                n0 = m * clkp / ref;
                n1 = (ref + m * clkp - 1) / ref;
            }
            if (n0 > max_n)
                break;
            for (u32 n = n0; n <= n1; n++) {
                if (n < min_n)
                    continue;
                u32 v = n * ref / m;
                if (v < min_vco || v > max_vco)
                    continue;
                u32 out = v >> p;
                u32 delta = clk > out ? clk - out : out - clk;
                if (delta < best) {
                    best = delta;
                    best_m = m;
                    best_n = n;
                    best_p = p;
                }
                if (delta == 0 || (!exact && clk / delta > 218)) {
                    n = max_n;
                    p = hi;
                    m = max_m;
                }
            }
        }
    }
    pll->m_p = best_p;
    pll->m_m = best_m;
    pll->m_n = best_n;
    if (best_m == 0)
        return 0;
    return ref * best_n / ((best_m << best_p) * 10);
}

extern u32 g_rsx28_override_a;
extern u32 g_rsx28_override_b;

int rsx28_get_overrides(void *, void *, u32 *a, u32 *b)
{
    u32 v = g_rsx28_override_a;
    *a = v == ~0U ? 1 : v;
    u32 w = g_rsx28_override_b;
    *b = w != ~0U ? w : 0;
    return 0;
}

struct rsx28_setting {
    u32 m_0;
    u32 m_id;
    u32 m_8[4];
    u32 m_24;
    u32 m_kind;
    u32 m_32;
    u32 m_v[5];
};

int rsx28_setting_equal(const rsx28_setting *a, const rsx28_setting *b)
{
    if (a->m_id != b->m_id || a->m_24 != b->m_24 || a->m_kind != b->m_kind)
        return 0;
    switch (b->m_kind) {
    case 1:
        if (a->m_v[0] != b->m_v[0] || a->m_v[1] != b->m_v[1])
            return 0;
        return a->m_v[2] == b->m_v[2];
    case 2:
        if (a->m_v[0] != b->m_v[0] || a->m_v[1] != b->m_v[1] || a->m_v[2] != b->m_v[2]
            || a->m_v[3] != b->m_v[3])
            return 0;
        return a->m_v[4] == b->m_v[4];
    case 3:
        return a->m_v[0] == b->m_v[0];
    }
    return 0;
}

extern u32 g_rsx28_mem_timings[];

u32 *rsx28_get_mem_timings()
{
    return g_rsx28_mem_timings;
}

void rsx28_read_fuse_block(u32 *out, u32 addr)
{
    u32 saved = reg_rd(0x1540);
    reg_wr(0xC000, (addr << 16 & 0x3FFF0000) | 1);
    for (u64 n = 0xFFFFF; ((reg_rd(0xC000) >> 8) & 0x1F) != 2;)
        if (--n == 0)
            abend("RSX driver: Reading fuse-data failed");
    out[0] = reg_rd(0xC010);
    out[1] = reg_rd(0xC014);
    out[2] = reg_rd(0xC018);
    out[3] = reg_rd(0xC01C);
    reg_wr(0xC000, 1);
    for (u64 n = 0xFFFFF; ((reg_rd(0xC000) >> 8) & 0x1F) != 2;)
        if (--n == 0)
            abend("RSX driver: Reading fuse-data failed");
    reg_wr(0x1540, saved);
}

extern u32 g_rsx28_fuses_read;

struct rsx28_fuse_block {
    u32 w[4];
};

void rsx28_read_fuses()
{
    if (g_rsx28_fuses_read == 0) {
        rsx28_fuse_block b = { { 0, 0, 0, 0 } };
        rsx28_fuse_block *f = (rsx28_fuse_block *)g_rsx_fuses;
        rsx28_read_fuse_block(b.w, 0);
        f[0] = b;
        rsx28_read_fuse_block(b.w, 128);
        f[1] = b;
        rsx28_read_fuse_block(b.w, 256);
        f[2] = b;
        rsx28_read_fuse_block(b.w, 384);
        f[3] = b;
        rsx28_read_fuse_block(b.w, 512);
        f[4] = b;
        rsx28_read_fuse_block(b.w, 640);
        f[5] = b;
        rsx28_read_fuse_block(b.w, 768);
        f[6] = b;
    }
    g_rsx28_fuses_read = 1;
}

void rsx28_fb_init(long a1, long a2, char a3)
{
  int v4;
  unsigned int v5;
  u32 * v6;
  int * v7;
  int * v8;
  u32 * v9;
  int v10;
  int v11;

  v4 = (a3 & 5) - 1;
  v5 = (unsigned int)v4 >> 31;
  if ( v4 < 0 )
    v6 = ((u32 *)g_35c238);
  else
    v6 = ((u32 *)g_35c260);
  v7 = ((int *)g_35c1f0);
  v8 = ((int *)g_35c1ec);
  v6[1] = ((abs32(*v8) - 1) >> 21) & 0x400 | ((abs32(*v7) - 1) >> 23) & 0x100 | v6[1] & 0xFFFFFAFF;
  eieio();
  RSXREG(0x100A50) = 1397079;
  eieio(); eieio();
  RSXREG(0x100A54) = 1397079;
  eieio(); eieio();
  RSXREG(0x1000C0) = 25;
  eieio(); eieio();
  RSXREG(0x100A40) = -2086887928;
  eieio(); eieio();
  RSXREG(0x100A44) = -2086887928;
  eieio(); eieio();
  RSXREG(0x100080) = -67108832;
  eieio(); eieio();
  RSXREG(0x100084) = 53021;
  eieio(); eieio();
  eieio();
  eieio();
  eieio();
  RSXREG(0x1002D0) = 1;
  eieio(); eieio();
  RSXREG(0x100200) = 1124098929;
  eieio(); eieio();
  RSXREG(0x100204) = 21270528;
  eieio(); eieio();
  RSXREG(0x100214) = 176;
  eieio();
  v9 = ((u32 *)((char *)g_rsx28_mem_timings));
  eieio();
  RSXREG(0x100220) = v9[4];
  eieio();
  eieio();
  RSXREG(0x100224) = v9[5];
  eieio();
  eieio();
  RSXREG(0x100228) = v9[6];
  eieio();
  eieio();
  RSXREG(0x10022C) = v9[7];
  eieio();
  eieio();
  RSXREG(0x100230) = v9[8];
  eieio();
  eieio();
  RSXREG(0x100234) = v9[9];
  eieio();
  eieio();
  RSXREG(0x100238) = v9[10];
  eieio();
  eieio();
  RSXREG(0x10023C) = v9[11];
  eieio();
  eieio();
  RSXREG(0x100240) = v9[12];
  eieio(); eieio();
  RSXREG(0x100AB0) = 1376258;
  eieio(); eieio();
  RSXREG(0x100A5C) = 0x8000;
  eieio(); eieio();
  RSXREG(0x100C00) = 4097;
  eieio(); eieio();
  RSXREG(0x100C04) = 4097;
  eieio(); eieio();
  eieio();
  RSXREG(0x100A40) = 127704584;
  eieio(); eieio();
  RSXREG(0x100A44) = 127704584;
  eieio(); eieio();
  RSXREG(0x100218) = 17;
  eieio();
  eieio();
  eieio(); eieio();
  RSXREG(0x100C3C) = RSXREG(0x100C38) & 0xFFCFFDFF | 0x200000;
  RSXREG(0x100C38) = RSXREG(0x100C38) & 0xFFCFFDFF | 0x200000;
  eieio(); eieio();
  RSXREG(0x10021C) = 1;
  eieio();
  rsx_delay_usec(2u);
  eieio();
  eieio(); eieio();
  eieio(); eieio();
  eieio(); eieio();
  RSXREG(0x1002D4) = 1;
  eieio(); eieio();
  RSXREG(0x1002D8) = 1;
  eieio();
  eieio();
  RSXREG(0x1002C8) = v6[9];
  eieio();
  eieio();
  RSXREG(0x1002E0) = v6[2];
  eieio();
  eieio();
  RSXREG(0x1002C4) = v6[1];
  eieio();
  eieio();
  RSXREG(0x100200) = (((*v8 >> 31) - ((*v8 >> 31) ^ *v8)) & 0x80000000) + 1124098929;
  eieio(); eieio();
  v10 = __ROR4__(__ROL4__(RSXREG(0x100AB0), 9) & 0x7FFFFFFF, 9) | 0x400000;
  if ( *v7 == 0 )
    v10 = __ROR4__(__ROL4__(RSXREG(0x100AB0), 9) & 0x7FFFFFFF, 9);
  eieio();
  RSXREG(0x100AB0) = v10;
  eieio();
  eieio();
  RSXREG(0x1002E0) = v6[3];
  eieio();
  eieio();
  RSXREG(0x1002CC) = v6[5];
  eieio();
  eieio();
  RSXREG(0x1002CC) = v6[6];
  eieio();
  eieio();
  RSXREG(0x1002CC) = v6[7];
  eieio();
  if ( v5 != 0 )
  {
    eieio();
    RSXREG(0x1002CC) = v6[8];
    eieio();
  }
  eieio();
  RSXREG(0x1002C0) = *v6;
  eieio(); eieio();
  eieio(); eieio();
  RSXREG(0x1002D0) = 1;
  eieio(); eieio();
  RSXREG(0x1002D8) = 1;
  eieio(); eieio();
  do
    eieio();
  while ( RSXREG(0x1002D8) != 0 );
  rsx_delay_usec(1u);
  eieio();
  eieio();
  RSXREG(0x100A40) = __ROR4__(__ROL4__(RSXREG(0x100A40), 4) & 0x7FFFFFFF, 4);
  eieio(); eieio();
  RSXREG(0x100A44) = RSXREG(0x100A40);
  eieio();
  eieio();
  RSXREG(0x1002E0) = v6[4];
  eieio();
  v11 = RSXREG(0x100A40) | 0x8000000;
  rsx_delay_usec(1u);
  eieio();
  RSXREG(0x100A40) = v11;
  eieio(); eieio();
  RSXREG(0x100A44) = v11;
  eieio();
  rsx_delay_usec(1u);
  eieio();
  RSXREG(0x1002E0) = v6[3];
  eieio(); eieio();
  RSXREG(0x100328) = 134414612;
  eieio(); eieio();
  RSXREG(0x10032C) = -59137;
  eieio(); eieio();
  RSXREG(0x100330) = -859025340;
  eieio(); eieio();
  RSXREG(0x100334) = 858988578;
  eieio(); eieio();
  RSXREG(0x100338) = 10;
  eieio(); eieio();
  RSXREG(0x10033C) = 299654;
  eieio(); eieio();
  RSXREG(0x100340) = 507;
  eieio(); eieio();
  RSXREG(0x100344) = 0;
  eieio(); eieio();
  RSXREG(0x100348) = 0;
  eieio(); eieio();
  RSXREG(0x100350) = 17418;
  eieio(); eieio();
  eieio();
  RSXREG(0x100900) = *v9;
  eieio();
  eieio();
  RSXREG(0x100914) = v9[28];
  eieio(); eieio();
  RSXREG(0x100930) = 0;
  eieio(); eieio();
  RSXREG(0x100934) = 0;
  eieio(); eieio();
  RSXREG(0x100920) = 572662306;
  eieio(); eieio();
  RSXREG(0x100924) = 572662306;
  eieio();
  eieio();
  RSXREG(0x100EE0) = v9[63];
  eieio();
  eieio();
  RSXREG(0x100EE8) = v9[64];
  eieio();
  eieio();
  RSXREG(0x100EF0) = v9[65];
  eieio();
  eieio();
  RSXREG(0x100EF8) = v9[66];
  eieio();
  eieio();
  RSXREG(0x100EE4) = v9[67];
  eieio();
  eieio();
  RSXREG(0x100EEC) = v9[68];
  eieio();
  eieio();
  RSXREG(0x100EF4) = v9[69];
  eieio();
  eieio();
  RSXREG(0x100EFC) = v9[70];
  eieio();
  eieio();
  RSXREG(0x100ED8) = v9[71];
  eieio();
  eieio();
  RSXREG(0x100EDC) = v9[72];
  eieio();
  eieio();
  RSXREG(0x100C38) = v9[73];
  eieio();
  eieio();
  RSXREG(0x100C3C) = v9[74];
  eieio();
  eieio();
  RSXREG(0x100C18) = v9[75];
  eieio();
  eieio();
  RSXREG(0x100C20) = v9[76];
  eieio();
  eieio();
  RSXREG(0x100C28) = v9[77];
  eieio();
  eieio();
  RSXREG(0x100C30) = v9[78];
  eieio();
  eieio();
  RSXREG(0x100C1C) = v9[79];
  eieio();
  eieio();
  RSXREG(0x100C24) = v9[80];
  eieio();
  eieio();
  RSXREG(0x100C2C) = v9[81];
  eieio();
  eieio();
  RSXREG(0x100C34) = v9[82];
  eieio();
  eieio();
  RSXREG(0x100440) = v9[16];
  eieio();
  eieio();
  RSXREG(0x100444) = v9[17];
  eieio();
  eieio();
  RSXREG(0x100450) = v9[18];
  eieio();
  eieio();
  RSXREG(0x100454) = v9[19];
  eieio();
  eieio();
  RSXREG(0x100460) = v9[20];
  eieio();
  eieio();
  RSXREG(0x100464) = v9[21];
  eieio();
  eieio();
  RSXREG(0x100470) = v9[22];
  eieio();
  eieio();
  RSXREG(0x100474) = v9[23];
  eieio();
  eieio();
  RSXREG(0x100480) = v9[24];
  eieio();
  eieio();
  RSXREG(0x100484) = v9[25];
  eieio();
  eieio();
  RSXREG(0x100490) = v9[26];
  eieio();
  eieio();
  RSXREG(0x100494) = v9[27];
  eieio();
  eieio();
  RSXREG(0x100400) = v9[49];
  eieio();
  eieio();
  RSXREG(0x100404) = v9[50];
  eieio();
  eieio();
  RSXREG(0x100408) = v9[51];
  eieio();
  eieio();
  RSXREG(0x10040C) = v9[52];
  eieio();
  eieio();
  RSXREG(0x100410) = v9[53];
  eieio();
  eieio();
  RSXREG(0x100940) = v9[29];
  eieio();
  eieio();
  RSXREG(0x100944) = v9[30];
  eieio();
  eieio();
  RSXREG(0x100950) = v9[31];
  eieio();
  eieio();
  RSXREG(0x100954) = v9[32];
  eieio();
  eieio();
  RSXREG(0x100960) = v9[33];
  eieio();
  eieio();
  RSXREG(0x100964) = v9[34];
  eieio();
  eieio();
  RSXREG(0x100970) = v9[35];
  eieio();
  eieio();
  RSXREG(0x100974) = v9[36];
  eieio();
  eieio();
  RSXREG(0x100980) = v9[37];
  eieio();
  eieio();
  RSXREG(0x100984) = v9[38];
  eieio();
  eieio();
  RSXREG(0x100990) = v9[39];
  eieio();
  eieio();
  RSXREG(0x100994) = v9[40];
  eieio();
  eieio();
  RSXREG(0x100A00) = v9[41];
  eieio();
  eieio();
  RSXREG(0x100A04) = v9[42];
  eieio();
  eieio();
  RSXREG(0x100A10) = v9[43];
  eieio();
  eieio();
  RSXREG(0x100A14) = v9[44];
  eieio();
  eieio();
  RSXREG(0x100A20) = v9[45];
  eieio();
  eieio();
  RSXREG(0x100A24) = v9[46];
  eieio();
  eieio();
  RSXREG(0x100A30) = v9[47];
  eieio();
  eieio();
  RSXREG(0x100A34) = v9[48];
  eieio();
  eieio();
  RSXREG(0x100420) = v9[54];
  eieio();
  eieio();
  RSXREG(0x100424) = v9[55];
  eieio();
  eieio();
  RSXREG(0x100428) = v9[56];
  eieio();
  eieio();
  RSXREG(0x10042C) = v9[57];
  eieio();
  eieio();
  RSXREG(0x100430) = v9[58];
  eieio();
  eieio();
  RSXREG(0x100434) = v9[59];
  eieio();
  eieio();
  RSXREG(0x100438) = v9[60];
  eieio();
  eieio();
  RSXREG(0x10043C) = v9[61];
  eieio(); eieio();
  eieio();
  RSXREG(0x100D00) = __ROR4__(__ROL4__(RSXREG(0x100D00), 10) & 0x3FFFFFF, 10) | 0x40000;
  eieio(); eieio();
  RSXREG(0x100354) = 2054;
  eieio(); eieio();
  RSXREG(0x100218) = 16777217;
  eieio(); eieio();
  RSXREG(0x100210) = 0x80000000;
  eieio();
  return;
}

void rsx28_set_clocks(unsigned int a1)
{
  long result = 0;
  u32 * v2;
  unsigned int * v3;
  long v4;
  unsigned int v5;
  u32 * v6;
  unsigned int v9;
  unsigned int v10;
  unsigned int v11;
  int v12;
  bool v13;
  int v14;
  u32 * v15;
  int v16;
  int v17;
  int v18;
  int v19;
  int v20;
  int v21;
  bool v22;
  long v23;
  char v24;
  unsigned int v25;
  long v26;
  unsigned int * v28;
  int v29;
  int v30;
  int v31;
  int v32;
  int v33;
  int v34;
  int v35;
  int v36;
  long i;
  unsigned int v38;
  unsigned int v39;
  unsigned int v40;
  int v41;
  unsigned int v43;
  char v44;
  char v45;
  char v46;
  int v47;
  int v49;
  int v50;
  int v51;
  int v52;
  int v54;
  unsigned int v55;
  int v56;
  int v57;
  int v58;
  int v59;
  int v60;
  int v61;
  int v62;
  unsigned int v63;
  u32 * v64;
  unsigned int v65;
  u32 * v66;
  long v67;
  int v68;
  int v69;
  int v70;
  int v71;
  int v72;
  unsigned int v73;
  unsigned int v74;
  unsigned int v75;
  unsigned int v76;
  u32 * v77;
  u32 * v78;
  int v79;
  int v80;
  int v81;
  int v82;
  long v83;
  long v84;
  long v85;
  long v86;
  unsigned int v87;
  unsigned int v88;
  unsigned int v89;
  u32 * v90;
  unsigned int v91;
  u32 * v92;
  long v93;
  int v94;
  int v95;
  int v96;
  int v97;
  long v98;
  int v99;
  int v100;
  unsigned int v101;
  u32 * v102;
  unsigned int v103;
  unsigned int v104;
  int v105;
  unsigned int v106;
  unsigned int v107;
  int v108;
  int v109;
  int v110;
  int v111;
  int v112;
  int v113;
  unsigned int v114;
  int v115;
  int v116;
  int v117;
  int v118;
  int v119;
  unsigned int v120;
  int v121;
  unsigned int v122;
  unsigned int v123;
  int v124;
  unsigned int v125;
  char v126;
  char v127;
  char v128;
  unsigned int v129;
  unsigned int v130;
  unsigned int v131;
  int v132;
  int v133;
  int v134;
  unsigned int v135;
  unsigned int v136;

  v2 = ((u32 *)g_3641a8);
  v3 = ((unsigned int *)g_35c22c);
  v4 = ((u64)g_3641d0);
  *v2 = 35;
  v2[1] = 11;
  v5 = *v3;
  v2[3] = 16;
  v2[4] = 8;
  v2[8] = 24;
  v2[2] = v5;
  v2[5] = 4;
  v2[9] = 2;
  *(u32 *)v4 = 32;
  *(u32 *)(v4 + 12) = 100;
  *(u32 *)(v4 + 16) = 120;
  *(u32 *)(v4 + 36) = 375;
  *(u32 *)(v4 + 40) = 2;
  *(u32 *)(v4 + 64) = 32;
  v2[6] = 255;
  v2[7] = 0;
  *(u32 *)(v4 + 8) = 0;
  *(u32 *)(v4 + 76) = 100;
  *(u32 *)(v4 + 100) = 375;
  *(u32 *)(v4 + 192) = 32;
  *(u32 *)(v4 + 204) = 100;
  *(u32 *)(v4 + 208) = 120;
  *(u32 *)(v4 + 80) = 120;
  *(u32 *)(v4 + 104) = 2;
  *(u32 *)(v4 + 128) = 32;
  *(u32 *)(v4 + 140) = 100;
  *(u32 *)(v4 + 144) = 120;
  *(u32 *)(v4 + 164) = 600;
  *(u32 *)(v4 + 168) = 2;
  *(u32 *)(v4 + 20) = 300;
  *(u32 *)(v4 + 24) = 0;
  *(u32 *)(v4 + 28) = 0;
  *(u32 *)(v4 + 32) = 0;
  *(u32 *)(v4 + 44) = 0;
  *(u32 *)(v4 + 4) = 255;
  *(u64 *)(v4 + 48) = 255;
  *(u32 *)(v4 + 56) = 255;
  *(u32 *)(v4 + 60) = 0;
  *(u32 *)(v4 + 68) = 255;
  *(u32 *)(v4 + 72) = 0;
  *(u32 *)(v4 + 84) = 300;
  *(u32 *)(v4 + 88) = 0;
  *(u32 *)(v4 + 92) = 0;
  *(u32 *)(v4 + 96) = 0;
  *(u32 *)(v4 + 108) = 0;
  *(u64 *)(v4 + 112) = 255;
  *(u32 *)(v4 + 120) = 255;
  *(u32 *)(v4 + 124) = 0;
  *(u32 *)(v4 + 132) = 255;
  v6 = ((u32 *)g_3642d0);
  *(u32 *)(v4 + 212) = 420;
  *(u32 *)(v4 + 228) = 600;
  *(u32 *)(v4 + 136) = 0;
  *(u32 *)(v4 + 148) = 400;
  *(u32 *)(v4 + 152) = 0;
  *(u32 *)(v4 + 156) = 0;
  *(u32 *)(v4 + 160) = 0;
  *(u32 *)(v4 + 172) = 0;
  *(u64 *)(v4 + 176) = 255;
  *(u32 *)(v4 + 184) = 255;
  *(u32 *)(v4 + 188) = 0;
  *(u32 *)(v4 + 196) = 255;
  *(u32 *)(v4 + 200) = 0;
  *(u32 *)(v4 + 232) = 2;
  *(u32 *)(v4 + 216) = 0;
  *(u32 *)(v4 + 220) = 0;
  *(u32 *)(v4 + 224) = 0;
  *(u32 *)(v4 + 236) = 0;
  *(u64 *)(v4 + 240) = 255;
  *(u32 *)(v4 + 248) = 255;
  *(u32 *)(v4 + 252) = 0;
  memset_stub(v6, 0, 128);
  v6[30] = 255;
  *(u32 *)(v4 + 20) = 300;
  *(u32 *)(v4 + 100) = 400;
  *(u32 *)(v4 + 212) = 500;
  v6[1] = 255;
  v6[2] = 255;
  v6[5] = 255;
  v6[6] = 255;
  v6[9] = 255;
  v6[10] = 255;
  v6[13] = 255;
  v6[14] = 255;
  v6[17] = 255;
  v6[18] = 255;
  v6[21] = 255;
  v6[22] = 255;
  v6[25] = 255;
  v6[26] = 255;
  v6[29] = 255;
  *(u32 *)(v4 + 164) = 650;
  *(u32 *)(v4 + 24) = 0;
  *(u32 *)(v4 + 28) = 0;
  *(u64 *)(v4 + 32) = 400;
  *(u32 *)(v4 + 84) = 500;
  *(u32 *)(v4 + 88) = 0;
  *(u32 *)(v4 + 92) = 0;
  *(u32 *)(v4 + 96) = 0;
  *(u32 *)(v4 + 148) = 500;
  *(u32 *)(v4 + 152) = 0;
  *(u32 *)(v4 + 156) = 0;
  *(u32 *)(v4 + 160) = 0;
  *(u32 *)(v4 + 216) = 0;
  *(u32 *)(v4 + 220) = 0;
  v9 = *v3;
  v10 = a1;
  *(u32 *)(v4 + 228) = 650;
  *(u32 *)(v4 + 224) = 0;
  v11 = a1;
  if ( a1 >= v9 )
    v11 = v9 - 1;
  v12 = 69632;
  v13 = true;
  v14 = *(u32 *)(((u64)v11 << 6) + v4 + 16);
  if ( v14 != 130 )
  {
    v12 = 4096;
    if ( v14 != 140 )
    {
      v12 = 0;
      v13 = v14 == 110;
    }
  }
  v15 = (u32 *)(((u64)v11 << 6) + v4);
  v16 = v15[5];
  v18 = 100 * v16 + 100 * v15[6];
  v19 = 100 * v16 + 100 * v15[7];
  v20 = 100 * v16 + 100 * v15[8];
  v21 = 100 * v15[9];
  v22 = v10 == 2;
  v17 = 100 * v16;
  if ( v22 )
  {
    v78 = ((u32 *)g_3648d0);
    if ( *(u64 *)(v78 + 9) != 0xFF000000FFL )
      v21 = 100 * ((unsigned int)(100 * v78[9]) / v78[10]);
    if ( *(u64 *)(v78 + 11) != 0xFF000000FFL && v18 != 100 * ((unsigned int)(100 * v78[11]) / v78[12]) )
    {
      v18 = 100 * ((unsigned int)(100 * v78[11]) / v78[12]);
      v19 = v18;
      v20 = v18;
    }
  }
  if ( v13 )
  {
    eieio();
    eieio();
    RSXREG(0x60081C) = v12 | RSXREG(0x60081C) & 0xFFFCCFFF;
    eieio();
    rsx_delay_usec(v2[9] << 6);
  }
  v23 = ((u64)g_3644e4);
  v122 = v21;
  v24 = *(u8 *)(v23 + 493);
  v25 = *(u32 *)(v23 + 872) / 0xAu;
  v126 = *(u8 *)(v23 + 492);
  v127 = v24;
  v120 = 5;
  v124 = 16;
  *(u32 *)(v23 + 828) = v25;
  v121 = 2;
  v125 = 1;
  v26 = rsx28_pll_calc((rsx28_clocks *)(v23), (rsx28_pll *)(&v120));
  v28 = ((unsigned int *)g_35c3f0);
  if ( *v28 > 4 )
    *v28 = 4;
  if ( v129 == 0 || v129 >= *v28 )
  {
    v29 = v121;
    if ( v121 != 1 )
      goto LABEL_14;
LABEL_56:
    if ( v122 == 50000 )
    {
      v61 = 2;
      v62 = 10;
    }
    else if ( (v122 ^ 0xFFFF0000) == 0xFFFFD6D8 )
    {
      v61 = 2;
      v62 = 11;
    }
    else
    {
      if ( (v122 ^ 0xFFFF0000) != 0xFFFF9C40 )
        goto LABEL_16;
      v61 = 4;
      v62 = 16;
    }
    if ( v129 != v61 || v130 != v62 || v131 != 0 )
    {
      v129 = v61;
      v130 = v62;
      v131 = 0;
    }
    goto LABEL_16;
  }
  v29 = v121;
  v129 *= 2;
  v130 *= 2;
  if ( v121 == 1 )
    goto LABEL_56;
LABEL_14:
  if ( v29 == 2 )
  {
    if ( v122 == 40000 )
    {
      v94 = 2;
      v95 = 16;
      v96 = 0;
    }
    else if ( (v122 ^ 0xFFFF0000) == 0xFFFFFDE8 )
    {
      v94 = 2;
      v95 = 26;
      v96 = 0;
    }
    else if ( v122 == 20000 )
    {
      v97 = 0;
      v90 = ((u32 *)g_3bc980);
LABEL_111:
      v102 = &v90[5 * v97];
      v96 = v102[4];
      v94 = v102[2];
      v95 = v102[3];
    }
    else
    {
      v90 = ((u32 *)g_3bc980);
      v91 = -1;
      v92 = v90;
      v93 = 132;
      v94 = -1;
      v95 = -1;
      v96 = -1;
      v26 = -1;
      v97 = 0;
      v98 = 20000;
      while ( 1 )
      {
        v99 = v122;
        v100 = v122;
        ++v97;
        if ( v122 < (unsigned int)v98 )
          v99 = v98;
        if ( v122 > (unsigned int)v98 )
          v100 = v98;
        v101 = v99 - v100;
        if ( v101 < v91 )
        {
          v91 = v101;
          v94 = v92[2];
          v26 = v98;
          v95 = v92[3];
          v96 = v92[4];
        }
        if ( --v93 == 0 )
          break;
        v98 = (unsigned int)v92[5];
        v92 += 5;
        if ( v122 == (u32)v98 )
          goto LABEL_111;
      }
      if ( v91 - 1 > 0xFFFFFFFD )
        goto LABEL_16;
      v122 = v26;
    }
    if ( v94 != v129 || v95 != v130 || v96 != v131 )
    {
      v129 = v94;
      v130 = v95;
      v131 = v96;
    }
    goto LABEL_16;
  }
  if ( (unsigned int)(v29 - 3) > 1 )
    goto LABEL_16;
  if ( v122 == 108000 )
  {
    v109 = 4;
    v110 = 14;
    v111 = 7;
    v112 = 16;
    v113 = 2;
    goto LABEL_123;
  }
  if ( v122 <= 0x1A5E0 )
  {
    if ( v122 != 74180 )
    {
      if ( v122 > 0x121C4 )
      {
        switch ( v122 ^ 0x10000 )
        {
          case 0x368Cu:
            v109 = 12;
            v110 = 53;
            v111 = 6;
            v112 = 16;
            v113 = 3;
            goto LABEL_123;
          case 0x4DFCu:
            v109 = 2;
            v110 = 8;
            v111 = 6;
            v112 = 19;
            v113 = 3;
            goto LABEL_123;
          case 0x220Au:
            v109 = 2;
            v110 = 9;
            v111 = 9;
            v112 = 22;
            v113 = 3;
            goto LABEL_123;
          default:
            break;
        }
        goto LABEL_164;
      }
      if ( (v122 ^ 0xFFFF0000) == 0xFFFFFDE8 )
      {
        v109 = 3;
        v110 = 13;
        v111 = 9;
        v112 = 20;
        v113 = 3;
        goto LABEL_123;
      }
      if ( (v122 ^ 0x10000) != 0x21BF )
        goto LABEL_164;
    }
    v109 = 13;
    v110 = 50;
    v111 = 7;
    v112 = 20;
    v113 = 3;
    goto LABEL_123;
  }
  if ( v122 == 148500 )
  {
    v109 = 2;
    v110 = 9;
    v111 = 9;
    v112 = 22;
    v113 = 2;
    goto LABEL_123;
  }
  if ( v122 > 0x24414 )
  {
    if ( (v122 ^ 0xFFFB0000) == 0xFFFF86FC )
    {
      v109 = 13;
      v110 = 50;
      v111 = 7;
      v112 = 20;
      v113 = 1;
      goto LABEL_123;
    }
    if ( (v122 ^ 0xFFFB0000) == 0xFFFF8828 )
    {
      v109 = 2;
      v110 = 9;
      v111 = 9;
      v112 = 22;
      v113 = 1;
      goto LABEL_123;
    }
    if ( (v122 ^ 0x20000) == 0x5990 )
    {
      v109 = 9;
      v110 = 22;
      v111 = 3;
      v112 = 14;
      v113 = 2;
      goto LABEL_123;
    }
  }
  else
  {
    if ( (v122 ^ 0x20000) == 0x1462 )
    {
      v109 = 12;
      v110 = 53;
      v111 = 7;
      v112 = 16;
      v113 = 2;
      goto LABEL_123;
    }
    if ( (v122 ^ 0x20000) == 0x437E )
    {
      v109 = 13;
      v110 = 50;
      v111 = 7;
      v112 = 20;
      v113 = 2;
LABEL_123:
      if ( v129 != v109 || v131 != v110 )
        goto LABEL_166;
      goto LABEL_165;
    }
  }
LABEL_164:
  v110 = v131;
  v109 = v129;
  v112 = v132;
  v111 = v130;
  v113 = v133;
LABEL_165:
  if ( v111 != v109 )
  {
LABEL_166:
    v131 = v110;
    v129 = v109;
    v132 = v112;
    v130 = v111;
    v133 = v113;
    goto LABEL_16;
  }
  if ( v132 != v112 )
  {
    v109 = v111;
    goto LABEL_166;
  }
  if ( v131 != v113 )
  {
    v109 = v111;
    goto LABEL_166;
  }
LABEL_16:
  eieio();
  if ( (RSXREG(0x4010) & 0x800000L) != 0 )
  {
    eieio();
    v30 = 0;
    v31 = 5;
    goto LABEL_18;
  }
  eieio();
  eieio();
  if ( RSXREG(0x4010) >= 0 )
  {
    v30 = 0;
    v31 = 2;
    v134 = 1;
    v136 = RSXREG(0x4010) & 0x80000000;
    v135 = RSXREG(0x4010) & 0x80000000;
LABEL_18:
    if ( v31 != v29 )
      goto LABEL_19;
    goto LABEL_47;
  }
  v30 = 1;
  v134 = RSXREG(0x4017);
  v135 = RSXREG(0x4016);
  v136 = HIWORD(RSXREG(0x4010)) & 7;
  if ( v29 != 2 )
    goto LABEL_19;
LABEL_47:
  if ( v124 != 16 || v125 != v30 || v30 != 1 || v134 != v129 || v135 != v130 || (int)(abs32(v136 ^ v131) - 1) >= 0 )
  {
LABEL_19:
    v32 = *((u32 *)((char *)&g_rsx28_override_a));
    if ( v32 == -1 )
      v32 = 1;
    v33 = 0;
    v34 = *((u32 *)((char *)&g_rsx28_override_b));
    if ( v34 != -1 )
      v33 = (32 * v34) & 0xE0;
    rsx28_read_fuses();
    eieio();
    eieio();
    eieio(); eieio();
    eieio();
    eieio();
    eieio(); eieio();
    eieio();
    eieio();
    RSXREG(0x4010) = __ROR4__(
                              __ROL4__(
                                __ROR4__(
                                  __ROL4__(
                                    __ROR4__(__ROL4__(RSXREG(0x4010), 3) & 0x1FFFFFFF, 3) | 0x10000000,
                                    12)
                                & 0x7FFFFFFF,
                                  12)
                              | 0x80000,
                                3)
                            & 0x7FFFFFFF,
                              3);
    eieio(); eieio();
    RSXREG(0x401C) = RSXREG(0x4010);
    eieio();
    v35 = (*(u32 *)(76L * v120 + v23 + 76) << 20) & 0x700000;
    eieio();
    RSXREG(0x4010) = v35 | (v131 << 16) & 0x70000 | 0x880000;
    eieio(); eieio();
    RSXREG(0x401C) = RSXREG(0x4010);
    eieio();
    v36 = (u8)v129 | ((u8)v130 << 8);
    if ( v122 > 0x9470 )
    {
      if ( v122 <= 0xAFC8 )
      {
        v36 |= 0x1000000u;
      }
      else if ( v122 <= 0xEA60 )
      {
        v36 |= 0x2000000u;
      }
      else
      {
        v36 |= 0x3000000u;
      }
    }
    eieio();
    RSXREG(0x4014) = v36;
    eieio(); eieio();
    RSXREG(0x4020) = v36;
    eieio();
    for ( i = 0x28000100C18L; i != 0x28000100C20L; i += 4 )
    {
      eieio();
      eieio();
      eieio();
      eieio();
      v38 = *(u32 *)(i + 8) & 0xFFFFFF00 | v33;
      v39 = *(u32 *)(i + 16) & 0xFFFFFF00 | v33;
      v40 = *(u32 *)(i + 24) & 0xFFFFFF00 | v33;
      eieio();
      *(u32 *)i = *(u32 *)i & 0xFFFFFF00 | v33;
      eieio(); eieio();
      *(u32 *)(i + 8) = v38;
      eieio(); eieio();
      *(u32 *)(i + 16) = v39;
      eieio(); eieio();
      *(u32 *)(i + 24) = v40;
      eieio();
    }
    eieio();
    RSXREG(0x4010) = (v32 << 11) & 0x800 | v35 | (v131 << 16) & 0x70000 | 0x80880000;
    eieio(); eieio();
    RSXREG(0x401C) = RSXREG(0x4010);
    eieio();
    v41 = RSXREG(0x4010) | 0x8000000;
    rsx_delay_usec(0x32u);
    eieio();
    eieio(); eieio();
    eieio();
    eieio();
    eieio(); eieio();
    eieio();
    eieio();
    eieio(); eieio();
    eieio();
    eieio();
    eieio(); eieio();
    eieio();
    eieio();
    RSXREG(0x4010) = __ROR4__(
                              __ROL4__(
                                __ROR4__(
                                  __ROL4__(__ROL4__(__ROR4__(v41 | 0x30001000, 13) & 0x7FFFFFFF, 13), 12) & 0x7FFFFFFF,
                                  12),
                                3)
                            & 0x7FFFFFFF,
                              3)
                          | 0x4000000;
    eieio(); eieio();
    RSXREG(0x401C) = RSXREG(0x4010);
    eieio();
    rsx_delay_usec(0x32u);
    v120 = 5;
    eieio();
    if ( (RSXREG(0x4010) & 0x80000L) != 0 )
    {
      v121 = 5;
      eieio();
      v43 = *(u32 *)(v23 + 828);
      v125 = 0;
      v123 = v43 >> (RSXREG(0x4011) & 7);
    }
    else
    {
      v120 = 5;
      v121 = 2;
      eieio();
      eieio();
      if ( RSXREG(0x4010) < 0 )
      {
        v83 = ((u64)g_3bc988);
        v84 = 132;
        v85 = 0;
        v86 = v83 - 8;
        while ( 1 )
        {
          v87 = v85++;
          if ( *(u32 *)v83 == RSXREG(0x4017)
            && *(u64 *)(v83 + 4) == __PAIR64__(RSXREG(0x4016), HIWORD(RSXREG(0x4010)) & 7) )
          {
            break;
          }
          v83 += 20;
          if ( --v84 == 0 )
            goto LABEL_97;
        }
        v88 = *(u32 *)(v86 + 20L * v87);
        if ( v88 == 0 )
        {
LABEL_97:
          v89 = v129;
          v88 = 0;
          if ( v129 != 0 )
          {
            v105 = *(u32 *)(v23 + 872);
            v129 = RSXREG(0x4017);
            v106 = v130 * v105;
            v130 = RSXREG(0x4016);
            v107 = v89 << v131;
            v108 = 8 * (v89 << v131);
            v131 = HIWORD(RSXREG(0x4010)) & 7;
            v123 = (v106 / (2 * v107 + v108)) >> 1;
            v125 = 1;
            goto LABEL_31;
          }
        }
        v123 = v88;
        v129 = RSXREG(0x4017);
        v125 = 1;
        v130 = RSXREG(0x4016);
        v131 = HIWORD(RSXREG(0x4010)) & 7;
        goto LABEL_31;
      }
      v123 = RSXREG(0x4010) & 0x80000000;
      v129 = 1;
      v130 = RSXREG(0x4010) & 0x80000000;
      v131 = RSXREG(0x4010) & 0x80000000;
      v125 = RSXREG(0x4010) & 0x80000000;
    }
LABEL_31:
    v124 = 16;
  }
  v44 = *(u8 *)(v23 + 584);
  v45 = *(u8 *)(v23 + 585);
  v46 = *(u8 *)(v23 + 586);
  *(u32 *)(v23 + 564) = v18;
  *(u32 *)(v23 + 656) = v20;
  *(u32 *)(v23 + 748) = v19;
  *(u32 *)(v23 + 552) = 1;
  *(u32 *)(v23 + 576) = 16;
  *(u32 *)(v23 + 556) = 1;
  *(u32 *)(v23 + 580) = 1;
  *(u32 *)(v23 + 644) = 1;
  *(u32 *)(v23 + 668) = 16;
  *(u32 *)(v23 + 648) = 1;
  *(u32 *)(v23 + 672) = 1;
  *(u32 *)(v23 + 736) = 1;
  *(u32 *)(v23 + 760) = 16;
  *(u32 *)(v23 + 740) = 1;
  *(u32 *)(v23 + 764) = 1;
  v122 = v17;
  v126 = v44;
  v127 = v45;
  v128 = v46;
  v47 = rsx28_pll_calc((rsx28_clocks *)(v23), (rsx28_pll *)(v23 + 552));
  v49 = *(u32 *)(v23 + 648);
  v50 = v47;
  if ( v49 == 1 )
  {
    v79 = rsx28_pll_calc((rsx28_clocks *)(v23), (rsx28_pll *)(v23 + 644));
    v52 = *(u32 *)(v23 + 740);
    v51 = v79;
    if ( v52 != 1 )
      goto LABEL_36;
  }
  else
  {
    v51 = 100;
    if ( v49 == 2 )
    {
      v104 = *(u32 *)(v23 + 872);
      *(u32 *)(v23 + 644) = 5;
      *(u32 *)(v23 + 668) = 16;
      *(u32 *)(v23 + 648) = 2;
      *(u32 *)(v23 + 672) = 1;
      *(u32 *)(v23 + 828) = v104 / 0xA;
      v51 = rsx28_pll_calc((rsx28_clocks *)(v23), (rsx28_pll *)(v23 + 644));
    }
    v52 = *(u32 *)(v23 + 740);
    if ( v52 != 1 )
    {
LABEL_36:
      if ( v52 == 2 )
      {
        v103 = *(u32 *)(v23 + 872);
        *(u32 *)(v23 + 736) = 5;
        *(u32 *)(v23 + 760) = 16;
        *(u32 *)(v23 + 740) = 2;
        *(u32 *)(v23 + 764) = 1;
        *(u32 *)(v23 + 828) = v103 / 0xA;
        result = rsx28_pll_calc((rsx28_clocks *)(v23), (rsx28_pll *)(v23 + 736));
      }
      if ( *(u32 *)(v23 + 568) != v50 )
        goto LABEL_39;
      goto LABEL_85;
    }
  }
  result = rsx28_pll_calc((rsx28_clocks *)(v23), (rsx28_pll *)(v23 + 736));
  if ( *(u32 *)(v23 + 568) == v50 )
  {
LABEL_85:
    if ( *(u32 *)(v23 + 660) == v51 && *(u32 *)(v23 + 752) == (u32)result )
      return;
  }
LABEL_39:
  v54 = *(u32 *)(v23 + 556);
  *(u32 *)(v23 + 580) = 1;
  if ( v54 == 1 )
  {
    v80 = *(u32 *)(v23 + 564);
    if ( v80 == 50000 )
    {
      v81 = 2;
      v82 = 10;
    }
    else if ( (v80 ^ 0xFFFF0000) == 0xFFFFD6D8 )
    {
      v81 = 2;
      v82 = 11;
    }
    else
    {
      if ( (v80 ^ 0xFFFF0000) != 0xFFFF9C40 )
        goto LABEL_42;
      v81 = 4;
      v82 = 16;
    }
    if ( *(u32 *)(v23 + 588) != v81 || *(u32 *)(v23 + 592) != v82 || *(u32 *)(v23 + 596) != 0 )
    {
      *(u32 *)(v23 + 588) = v81;
      *(u32 *)(v23 + 592) = v82;
      *(u32 *)(v23 + 596) = 0;
    }
    goto LABEL_42;
  }
  if ( v54 != 2 )
  {
    if ( (unsigned int)(v54 - 3) > 1 )
      goto LABEL_42;
    v114 = *(u32 *)(v23 + 564);
    if ( v114 == 108000 )
    {
      v115 = 4;
      v116 = 14;
      v117 = 7;
      v118 = 16;
      v119 = 2;
      goto LABEL_141;
    }
    if ( v114 > 0x1A5E0 )
    {
      if ( v114 == 148500 )
      {
        v115 = 2;
        v116 = 9;
        v117 = 9;
        v118 = 22;
        v119 = 2;
        goto LABEL_141;
      }
      if ( v114 > 0x24414 )
      {
        if ( (v114 ^ 0xFFFB0000) == 0xFFFF86FC )
        {
          v115 = 13;
          v116 = 50;
          v117 = 7;
          v118 = 20;
          v119 = 1;
          goto LABEL_141;
        }
        if ( (v114 ^ 0xFFFB0000) == 0xFFFF8828 )
        {
          v115 = 2;
          v116 = 9;
          v117 = 9;
          v118 = 22;
          v119 = 1;
          goto LABEL_141;
        }
        if ( (v114 ^ 0x20000) == 0x5990 )
        {
          v115 = 9;
          v116 = 22;
          v117 = 3;
          v118 = 14;
          v119 = 2;
          goto LABEL_141;
        }
      }
      else
      {
        if ( (v114 ^ 0x20000) == 0x1462 )
        {
          v115 = 12;
          v116 = 53;
          v117 = 7;
          v118 = 16;
          v119 = 2;
          goto LABEL_141;
        }
        if ( (v114 ^ 0x20000) == 0x437E )
        {
          v115 = 13;
          v116 = 50;
          v117 = 7;
          v118 = 20;
          v119 = 2;
LABEL_141:
          if ( *(u32 *)(v23 + 588) != v115 || *(u32 *)(v23 + 596) != v116 )
            goto LABEL_173;
          goto LABEL_172;
        }
      }
LABEL_171:
      v116 = *(u32 *)(v23 + 596);
      v115 = *(u32 *)(v23 + 588);
      v118 = *(u32 *)(v23 + 600);
      v117 = *(u32 *)(v23 + 592);
      v119 = *(u32 *)(v23 + 604);
LABEL_172:
      if ( v115 == v117 && *(u32 *)(v23 + 600) == v118 && *(u32 *)(v23 + 596) == v119 )
        goto LABEL_42;
LABEL_173:
      *(u32 *)(v23 + 596) = v116;
      *(u32 *)(v23 + 588) = v115;
      *(u32 *)(v23 + 600) = v118;
      *(u32 *)(v23 + 592) = v117;
      *(u32 *)(v23 + 604) = v119;
      goto LABEL_42;
    }
    if ( v114 != 74180 )
    {
      if ( v114 > 0x121C4 )
      {
        switch ( v114 ^ 0x10000 )
        {
          case 0x368Cu:
            v115 = 12;
            v116 = 53;
            v117 = 6;
            v118 = 16;
            v119 = 3;
            goto LABEL_141;
          case 0x4DFCu:
            v115 = 2;
            v116 = 8;
            v117 = 6;
            v118 = 19;
            v119 = 3;
            goto LABEL_141;
          case 0x220Au:
            v115 = 2;
            v116 = 9;
            v117 = 9;
            v118 = 22;
            v119 = 3;
            goto LABEL_141;
          default:
            break;
        }
        goto LABEL_171;
      }
      if ( (v114 ^ 0xFFFF0000) == 0xFFFFFDE8 )
      {
        v115 = 3;
        v116 = 13;
        v117 = 9;
        v118 = 20;
        v119 = 3;
        goto LABEL_141;
      }
      if ( (v114 ^ 0x10000) != 0x21BF )
        goto LABEL_171;
    }
    v115 = 13;
    v116 = 50;
    v117 = 7;
    v118 = 20;
    v119 = 3;
    goto LABEL_141;
  }
  v63 = *(u32 *)(v23 + 564);
  if ( v63 == 40000 )
  {
    v68 = 2;
    v69 = 16;
    v70 = 0;
  }
  else if ( (v63 ^ 0xFFFF0000) == 0xFFFFFDE8 )
  {
    v68 = 2;
    v69 = 26;
    v70 = 0;
  }
  else if ( v63 == 20000 )
  {
    v72 = 0;
    v66 = ((u32 *)g_3bc980);
LABEL_73:
    v77 = &v66[5 * v72];
    v70 = v77[4];
    v68 = v77[2];
    v69 = v77[3];
  }
  else
  {
    v64 = ((u32 *)g_3bc980);
    v65 = -1;
    v66 = v64;
    v67 = 132;
    v68 = -1;
    v69 = -1;
    v70 = -1;
    v71 = -1;
    v72 = 0;
    v73 = 20000;
    while ( 1 )
    {
      v74 = *(u32 *)(v23 + 564);
      v75 = v74;
      ++v72;
      if ( v63 < v73 )
        v74 = v73;
      if ( v63 > v73 )
        v75 = v73;
      v76 = v74 - v75;
      if ( v76 < v65 )
      {
        v65 = v76;
        v68 = v64[2];
        v71 = v73;
        v69 = v64[3];
        v70 = v64[4];
      }
      if ( --v67 == 0 )
        break;
      v73 = v64[5];
      v64 += 5;
      if ( v63 == v73 )
        goto LABEL_73;
    }
    if ( v65 - 1 > 0xFFFFFFFD )
      goto LABEL_42;
    *(u32 *)(v23 + 564) = v71;
  }
  if ( *(u32 *)(v23 + 588) != v68 || *(u32 *)(v23 + 592) != v69 || *(u32 *)(v23 + 596) != v70 )
  {
    *(u32 *)(v23 + 588) = v68;
    *(u32 *)(v23 + 592) = v69;
    *(u32 *)(v23 + 596) = v70;
  }
LABEL_42:
  v55 = 0;
  v56 = *(u32 *)(v23 + 588);
  v57 = *(u32 *)(v23 + 596);
  v58 = *(u32 *)(v23 + 592);
  v59 = (v57 << 16) & 0x70000;
  v60 = *((u32 *)g_35c200);
  if ( v56 != 0 )
    v55 = v58 * *(u32 *)(v23 + 884) / (unsigned int)(10 * (v56 << v57));
  *(u32 *)(v23 + 568) = v55;
  eieio();
  RSXREG(0x4028) = (v60 << 31) | v59 | 0xC00;
  eieio(); eieio();
  RSXREG(0x402C) = (u8)v56 | (v58 << 8) & 0xFF00;
  eieio();
  rsx_delay_usec(*(u32 *)(v23 + 840) / 0x3E8u);
  rsx_delay_usec(0x1388u);
  eieio();
  RSXREG(0x4028) = v59 | 0x80000800;
  eieio();
  return;
}

long rsx28_set_clock_level(int a1, int a2)
{
  long v3;
  signed int v4;

  v3 = a2;
  if ( a1 == 0xFFFFFFF )
  {
    v4 = 0;
    if ( *((u32 *)g_35c3ec) == 0 )
      goto LABEL_4;
  }
  if ( a2 != a1 )
  {
    v4 = a2;
LABEL_4:
    v3 = v4;
    rsx28_set_clocks(v4);
  }
  return v3;
}

void rsx28_gddr5_train();

void rsx28_post()
{
  u32 * v1;
  int v3;
  long v4;
  u32 * v5;
  bool v6;
  int * v7;
  u8 v8;
  long v9;
  long v10;
  long v12;
  long v14;
  u64 v16;
  u64 v17;
  long v18;
  long v19;
  u32 * v20;
  long i;
  int v22;
  int v23;
  u32 * v24;
  u32 * v25;
  u32 * v26;
  u32 * v27;
  u32 * v28;
  u32 * v29;
  u32 * v30;
  u32 * v31;
  u32 * v32;
  long v33;
  long v34;
  long v35;
  long v36;
  long v37;
  long v38;
  long v39;
  unsigned int * v41;
  u64 v42;
  long v43;
  u64 v45;
  int v46;
  long v47;
  u64 v48;
  u64 v49;
  long v50;
  long v51;
  long v52;
  long v53;
  unsigned int v55;
  unsigned int v56;
  u64 v58;
  bool v59;
  long v60;
  int v61;
  long v62;
  long v63;
  unsigned int v64;
  unsigned int v65;
  unsigned int v66;
  unsigned int v67;
  long v68;
  long v69;
  unsigned int * v72;
  long j;
  int v74;
  long v75;
  long v76;
  long v77;
  long v78;
  u64 v79;
  long v84;
  long v85;

  v1 = ((u32 *)g_3644e4);
  memset_stub(v1, 0, 888);
  v1[138] = 2;
  v1[184] = 4;
  v3 = 0;
  v1[161] = 3;
  v1[115] = 5;
  do
  {
    v4 = 19;
    v5 = &v1[19 * v3 + 1];
    do
    {
      *v5++ = 0;
      --v4;
    }
    while ( v4 != 0 );
    v6 = v3++ != 5;
  }
  while ( v6 );
  v1[2] = 405000;
  v1[4] = 1000000;
  v1[5] = 3000;
  v1[6] = 35000;
  v1[16] = 31;
  v1[20] = 300000;
  v1[21] = 700000;
  v1[24] = 14000;
  v1[1] = 100000;
  v1[3] = 400000;
  v1[7] = 25000;
  v1[8] = 100000;
  v1[9] = 1;
  v1[10] = 255;
  v1[11] = 1;
  v1[12] = 255;
  v1[14] = 31;
  v1[13] = 1;
  v1[15] = 1;
  v1[18] = 7;
  v1[17] = 0;
  v1[19] = 0;
  v1[39] = 300000;
  v1[40] = 700000;
  v1[43] = 14000;
  v1[45] = 50000;
  v1[47] = 1;
  v1[48] = 255;
  v1[49] = 8;
  v1[50] = 255;
  v1[56] = 7;
  v1[55] = 0;
  v1[57] = 0;
  v1[26] = 50000;
  v1[37] = 7;
  v1[38] = 0;
  v1[78] = 250000;
  v1[79] = 400000;
  v1[80] = 800000;
  v1[81] = 2000;
  v1[83] = 27000;
  v1[82] = 25000;
  v1[84] = 75000;
  v1[28] = 1;
  v1[29] = 255;
  v1[30] = 8;
  v1[31] = 255;
  v1[36] = 0;
  v1[58] = 100000;
  v1[59] = 250000;
  v1[60] = 400000;
  v1[61] = 800000;
  v1[62] = 2000;
  v1[64] = 27000;
  v1[63] = 25000;
  v1[65] = 75000;
  v1[68] = 8;
  v1[69] = 255;
  v1[66] = 1;
  v1[67] = 255;
  v1[72] = 8;
  v1[73] = 50;
  v1[70] = 1;
  v1[71] = 255;
  v1[74] = 1;
  v1[75] = v3;
  v1[77] = 100000;
  v1[87] = 8;
  v7 = ((int *)g_35c3ec);
  *v1 = 18;
  v1[91] = 8;
  v1[92] = 50;
  v1[90] = 255;
  v1[94] = v3;
  v1[220] = 54000;
  v1[221] = 100000;
  *v7 = 1;
  v1[88] = 255;
  v1[85] = 1;
  v1[86] = 255;
  v1[89] = 1;
  v1[93] = 1;
  v1[218] = 100000;
  v1[219] = 54000;
  eieio();
  eieio();
  v8 = RSXREG(0x3);
  rsx28_read_fuses();
  v85 = -1;
  v84 = -1;
  v10 = loader_params();
  v12 = v10;
  if ( v10 == 0 )
  {
    console_puts(((const char *)"rsx driver assert failed: post/post_rsx28.cc"));
    console_puts(((const char *)" : "));
    g_console.set_base(10);
    put_long(307);
    console_puts(((const char *)"\n"));
    abend(((const char *)"rsx driver assert failed"));
  }
  loader_param_get(v10, ((u64)"rsx.rdcy.1"), &v84);
  v14 = loader_param_get(v12, ((u64)"rsx.rdcy.2"), &v85);
  v16 = v85;
  v17 = v84;
  v18 = 0;
  v19 = 56;
  v20 = ((u32 *)g_3648d0);
  for ( i = 13; i != 0; --i )
  {
    while ( (unsigned int)v18 <= 7 )
    {
      ++v18;
      v22 = (u8)(v17 >> v19);
      v19 -= 8;
      *v20++ = v22;
      if ( --i == 0 )
        goto LABEL_10;
    }
    ++v18;
    v23 = (u8)(v16 >> ((u8)v19 + 64));
    v19 -= 8;
    *v20++ = v23;
  }
LABEL_10:
  v24 = ((u32 *)g_35c1f4);
  if ( *v24 == -1 )
    *v24 = 1;
  v25 = ((u32 *)g_35c1f8);
  if ( *v25 == -1 )
    *v25 = 40960;
  v26 = ((u32 *)g_35c1fc);
  if ( (*v26 & 0xFFFFFFFE) != 0 )
    *v26 = 0;
  v27 = ((u32 *)g_35c200);
  if ( (*v27 & 0xFFFFFFFE) != 0 )
    *v27 = 0;
  v28 = ((u32 *)g_35c204);
  if ( (*v28 & 0xFFFFFFFE) != 0 )
    *v28 = 1;
  v29 = ((u32 *)g_35c208);
  if ( (*v29 & 0xFFFFFFFE) != 0 )
    *v29 = 1;
  v30 = ((u32 *)g_35c20c);
  if ( (*v30 & 0xFFFFFFFE) != 0 )
    *v30 = 1;
  v31 = ((u32 *)g_35c210);
  if ( *v31 == -1 )
    *v31 = 1;
  v32 = ((u32 *)g_35c214);
  if ( *v32 == -1 )
    *v32 = 0;
  rsx28_read_fuses();
  v41 = ((unsigned int *)((char *)g_rsx_fuses));
  LODWORD(v42) = *((u32 *)g_35c218);
  if ( (u32)v42 == -1 )
  {
    v74 = v41[7] & 0xF;
    v75 = v41[10] & 0xFL;
    LODWORD(v37) = v74 << 15;
    LODWORD(v35) = (u32)v75 << 11;
    LODWORD(v38) = (u32)v75 << 15;
    LODWORD(v34) = 2 * v74;
    LODWORD(v36) = v74 << 11;
    LODWORD(v33) = 2 * v75;
    LODWORD(v75) = 32 * v75;
    v76 = (v75 + v38) & 0x88440;
    v77 = (v33 + v35) & 0x2110 | v76;
    v78 = (v34 + v36) & 0x2110 | ((unsigned int)(32 * v74) + v37) & 0x88440;
    LODWORD(v76) = (u32)v78 << 8;
    v42 = ((v76 + (u64)(unsigned int)((u32)v78 << 16) + v78) >> 20) & 0xF
        | (((unsigned int)((u32)v77 << 8) + (u64)(unsigned int)((u32)v77 << 16) + v77) >> 20) & 0xF;
  }
  eieio();
  eieio();
  RSXREG(0x600600) &= 0xFFFFFFE0;
  eieio(); eieio();
  eieio(); eieio();
  RSXREG(0x200) = 85000465;
  eieio();
  rsx28_read_fuses();
  if ( (v41[3] & 0x80000000) == 0 )
  {
    v45 = ((u64)*v41 >> 4) & 0xF;
    v46 = *((u32 *)g_35c21c);
    if ( v46 != -1 )
      goto LABEL_32;
  }
  else
  {
    v45 = ((u64)v41[2] >> 4) & 0xF;
    v46 = *((u32 *)g_35c21c);
    if ( v46 != -1 )
      goto LABEL_32;
  }
  LOBYTE(v46) = v45;
LABEL_32:
  rsx28_read_fuses();
  v48 = v41[3];
  v49 = (v48 >> 8) & 3;
  if ( (v48 & 0x80000000) == 0L )
    v49 = ((u64)v41[1] >> 8) & 3;
  if ( (u32)v49 != 0 || (v48 & 0x80000000) != 0L )
  {
    eieio();
    rsx28_read_fuses();
  }
  else
  {
    eieio();
    rsx28_read_fuses();
  }
  rsx28_read_fuses();
  rsx28_read_fuses();
  rsx28_read_fuses();
  rsx28_read_fuses();
  eieio();
  eieio();
  eieio(); eieio();
  eieio();
  RSXREG(0x600854) = 0;
  eieio(); eieio();
  eieio();
  RSXREG(0x60081C) = __ROL4__(__ROL4__(RSXREG(0x60081C), 16) & 0xFFFFF, 16);
  eieio();
  v55 = *((u32 *)g_35c224);
  v56 = *((u32 *)g_35c228);
  if ( v55 > 0x1FF )
  {
    eieio();
    if ( ((RSXREG(0x1540) >> 8) & 0x1FF) == 0x1FF )
    {
      eieio();
      eieio();
      RSXREG(0x1540) = __ROR4__(__ROL4__(RSXREG(0x1540), 15) & 0x7FFFFF, 15) | 0xFF00;
      eieio();
    }
    if ( v56 > 0x7F )
      goto LABEL_41;
LABEL_73:
    eieio();
    eieio();
    RSXREG(0x1540) = RSXREG(0x1540) & 0xFFFFFF00 | (u8)v56;
    eieio();
    goto LABEL_43;
  }
  eieio();
  eieio();
  RSXREG(0x1540) = __ROR4__(__ROL4__(RSXREG(0x1540), 15) & 0x7FFFFF, 15) | (v55 << 8) & 0x1FF00;
  eieio();
  if ( v56 <= 0x7F )
    goto LABEL_73;
LABEL_41:
  eieio();
  if ( RSXREG(0x1543) == 127 )
  {
    eieio();
    eieio();
    RSXREG(0x1540) = RSXREG(0x1540) & 0xFFFFFF00 | 0x3F;
    eieio();
  }
LABEL_43:
  eieio();
  eieio();
  RSXREG(0x1544) = 4095;
  eieio(); eieio();
  eieio();
  RSXREG(0x100210) = 0;
  eieio(); eieio();
  eieio();
  RSXREG(0xC040) = 805306368;
  eieio(); eieio();
  eieio();
  RSXREG(0x4000) = 0x10000;
  eieio(); eieio();
  eieio();
  RSXREG(0x680580) = 0;
  eieio();
  rsx28_set_clocks((((*v7 >> 31) - ((*v7 >> 31) ^ (unsigned int)*v7)) >> 30) & 2);
  rsx28_fb_init(v8 >> 4, (unsigned int)v42 + (v8 & 0xF), v46);
  eieio();
  eieio();
  RSXREG(0x4500) = 17;
  eieio();
  eieio();
  eieio();
  RSXREG(0x680510) = *v25;
  eieio(); eieio();
  eieio();
  RSXREG(0x1580) = __ROR4__(__ROL4__(RSXREG(0x1580), 2) & 0x3FFFFFFF, 2);
  eieio(); eieio();
  eieio();
  RSXREG(0x140) = 0;
  eieio(); eieio();
  eieio();
  RSXREG(0x200) = 118554897;
  eieio(); eieio();
  eieio();
  eieio();
  eieio();
  RSXREG(0x680608) = 0x100000;
  eieio(); eieio();
  eieio();
  RSXREG(0x682608) = 0x100000;
  eieio(); eieio();
  eieio();
  RSXREG(0x1084) = 2119241;
  eieio(); eieio();
  RSXREG(0x1088) = 4592;
  eieio(); eieio();
  RSXREG(0x108C) = 208;
  eieio(); eieio();
  RSXREG(0x1098) = 558498020;
  eieio(); eieio();
  eieio();
  eieio();
  v58 = v41[3];
  v59 = (v58 & 0x800) != 0;
  if ( (v58 & 0x80000000) == 0L )
    v59 = (v41[1] & 0x800L) != 0;
  LODWORD(v60) = 0;
  v61 = 0;
  LODWORD(v63) = 0;
  v6 = v59;
  LODWORD(v62) = 0;
  if ( v6 )
  {
    v63 = (v58 >> 23) & 3;
    v60 = (v58 >> 12) & 3;
    v61 = (u16)v58 >> 14;
    v62 = (v58 >> 25) & 7;
    if ( (v58 & 0x80000000) == 0L )
    {
      v79 = v41[1];
      v63 = (v79 >> 23) & 3;
      v60 = (v79 >> 12) & 3;
      v61 = (u16)v79 >> 14;
      v62 = (v79 >> 25) & 7;
    }
  }
  v64 = *((u32 *)g_35c3d4);
  if ( v64 > 3 )
    v64 = v60;
  v65 = *((u32 *)g_35c3d8);
  if ( v65 > 3 )
    v65 = v61;
  v66 = *((u32 *)g_35c3dc);
  if ( v66 > 7 )
    v66 = v62;
  v67 = *((u32 *)g_35c3e0);
  if ( v67 > 3 )
    v67 = v63;
  eieio();
  eieio();
  RSXREG(0x1530) = (v64 << 9) & 0x600
                        | (v67 << 20) & 0x300000
                        | (v65 << 12) & 0x3000
                        | (v66 << 16) & 0x70000
                        | RSXREG(0x1530) & 0xFFC8C9FF;
  eieio(); eieio();
  eieio();
  RSXREG(0x1584) &= 0xFFF00000;
  eieio(); eieio();
  eieio();
  RSXREG(0x100210) = 0x80000000;
  eieio(); eieio();
  eieio();
  RSXREG(0x680848) |= 0x100000u;
  eieio(); eieio();
  eieio();
  RSXREG(0x682848) |= 0x100000u;
  eieio(); eieio();
  eieio();
  RSXREG(0x680880) |= 0x40000u;
  eieio(); eieio();
  eieio();
  RSXREG(0x682880) |= 0x40000u;
  eieio(); eieio();
  eieio();
  RSXREG(0x1200) = 200764;
  eieio(); eieio();
  eieio();
  RSXREG(0xC040) = RSXREG(0xC040) & 0xF3FF0000 | 0xC000333;
  eieio(); eieio();
  eieio();
  RSXREG(0x680524) = 0;
  eieio(); eieio();
  eieio();
  eieio(); eieio();
  eieio();
  RSXREG(0x88208) = (4 * __ROR4__(RSXREG(0x88208), 2)) | 3;
  eieio(); eieio();
  RSXREG(0x8820C) = 0;
  eieio();
  v68 = 32;
  v69 = 0x28000088280L;
  do
  {
    eieio();
    *(u32 *)v69 = 50393089;
    eieio();
    v69 += 4;
    --v68;
  }
  while ( v68 != 0 );
  eieio();
  RSXREG(0x884C0) = 13072;
  eieio();
  rsx28_gddr5_train();
  eieio();
  RSXREG(0x11000CC) = 0;
  eieio(); eieio();
  RSXREG(0x11000D4) = 0;
  eieio(); eieio();
  RSXREG(0x11000DC) = 0x1000000;
  eieio();
  v72 = ((unsigned int *)g_3bc498);
  for ( j = 157; j != 0; --j )
  {
    eieio();
    *(u32 *)(*v72 + 0x28000000000L) = v72[1];
    eieio();
    v72 += 2;
  }
  eieio();
  eieio();
  RSXREG(0x400090) = __ROR4__(__ROL4__(RSXREG(0x400090), 13) & 0x7FFFFFFF, 13)
                        | (*((u32 *)g_3644d0) << 18) & 0x40000;
  eieio(); eieio();
  if ( *v32 == 2 )
  {
    eieio();
    RSXREG(0x6805C8) = __ROR4__(
                              __ROL4__(
                                __ROR4__(
                                  __ROL4__(
                                    __ROR4__(
                                      __ROL4__(
                                        __ROL4__(
                                          __ROR4__(
                                            __ROL4__(__ROR4__(RSXREG(0x6805C8), 13) & 0x7FFFFFFF, 13)
                                          | (*((u32 *)g_3644d4) << 12) & 0x1000,
                                            14)
                                        & 0x7FFFFFFF,
                                          14)
                                      | (*((u32 *)g_3644d8) << 13) & 0x2000,
                                        15)
                                    & 0x7FFFFFFF,
                                      15)
                                  | (*((u32 *)g_3644dc) << 16) & 0x10000,
                                    14)
                                & 0x7FFFFFFF,
                                  14)
                              | (*((u32 *)g_35c3e4) << 17) & 0x20000,
                                11)
                            & 0x7FFFFFFF,
                              11)
                          | (*((u32 *)g_35c3e8) << 20) & 0x100000;
    eieio(); eieio();
    eieio();
    RSXREG(0x4500) = __ROL4__(__ROR4__(RSXREG(0x4500), 12) & 0x7FFFFFFF, 12)
                          | (*((u32 *)g_3644e0) << 11) & 0x800;
    eieio();
  }
  else
  {
    eieio();
    RSXREG(0x6805C8) = __ROR4__(
                              __ROL4__(
                                __ROR4__(
                                  __ROL4__(__ROL4__(__ROR4__(RSXREG(0x6805C8), 14) & 0x3FFFFFFF, 14) | 0x2000, 14)
                                & 0x3FFFFFFF,
                                  14)
                              | 0x20000,
                                11)
                            & 0x7FFFFFFF,
                              11);
    eieio(); eieio();
    eieio();
    RSXREG(0x4500) = __ROL4__(__ROR4__(RSXREG(0x4500), 12) & 0x7FFFFFFF, 12);
    eieio();
  }
  if ( *v28 != 0 )
  {
    eieio();
    eieio();
    RSXREG(0x6805C8) = __ROR4__(__ROL4__(RSXREG(0x6805C8), 7) & 0x7FFFFFFF, 7) | 0x1000000;
    eieio();
    if ( *v29 != 0 )
      goto LABEL_62;
LABEL_67:
    eieio();
    eieio();
    RSXREG(0x1530) = __ROL4__(__ROR4__(RSXREG(0x1530), 12) & 0x7FFFFFFF, 12);
    eieio();
    if ( *v30 != 0 )
      goto LABEL_63;
LABEL_68:
    eieio();
    eieio();
    RSXREG(0x1530) = __ROR4__(__ROL4__(RSXREG(0x1530), 12) & 0x7FFFFFFF, 12);
    eieio();
    goto LABEL_64;
  }
  eieio();
  eieio();
  RSXREG(0x6805C8) = __ROR4__(__ROL4__(RSXREG(0x6805C8), 7) & 0x7FFFFFFF, 7);
  eieio();
  if ( *v29 == 0 )
    goto LABEL_67;
LABEL_62:
  eieio();
  eieio();
  RSXREG(0x1530) = __ROL4__(__ROR4__(RSXREG(0x1530), 12) & 0x7FFFFFFF, 12) | 0x800;
  eieio();
  if ( *v30 == 0 )
    goto LABEL_68;
LABEL_63:
  eieio();
  eieio();
  RSXREG(0x1530) = __ROR4__(__ROL4__(RSXREG(0x1530), 12) & 0x7FFFFFFF, 12) | 0x80000;
  eieio();
LABEL_64:
  eieio();
  RSXREG(0x68059C) = -2145255390;
  eieio();
  return;
}

void rsx28_graph_init(u32 result)
{
  eieio();
  RSXREG(0x4000C0) = 6;
  eieio(); eieio();
  RSXREG(0x400304) = 0;
  eieio(); eieio();
  RSXREG(0x400144) = 0;
  eieio(); eieio();
  RSXREG(0x40032C) = 16791849;
  eieio(); eieio();
  RSXREG(0x400330) = 14633;
  eieio(); eieio();
  RSXREG(0x400148) = 872939594;
  eieio(); eieio();
  RSXREG(0x40014C) = 822083584;
  eieio(); eieio();
  RSXREG(0x400150) = 0x1000000;
  eieio(); eieio();
  RSXREG(0x400154) = 0;
  eieio(); eieio();
  RSXREG(0x400158) = 26113;
  eieio(); eieio();
  RSXREG(0x40015C) = 0;
  eieio(); eieio();
  RSXREG(0x400220) = 14625;
  eieio(); eieio();
  RSXREG(0x400224) = result;
  eieio(); eieio();
  RSXREG(0x400228) = 0;
  eieio(); eieio();
  RSXREG(0x400710) = 536936449;
  eieio(); eieio();
  RSXREG(0x400840) = 0;
  eieio(); eieio();
  RSXREG(0x400860) = 0;
  eieio(); eieio();
  RSXREG(0x400880) = result;
  eieio(); eieio();
  RSXREG(0x4008A0) = 268435392;
  eieio(); eieio();
  RSXREG(0x400724) = 33589413;
  eieio(); eieio();
  RSXREG(0x4008FC) = 0;
  eieio(); eieio();
  RSXREG(0x400B00) = 240;
  eieio(); eieio();
  RSXREG(0x4008F8) = 0;
  eieio(); eieio();
  RSXREG(0x400B04) = 0;
  eieio(); eieio();
  RSXREG(0x400B08) = 0;
  eieio(); eieio();
  RSXREG(0x400B0C) = 185273100;
  eieio(); eieio();
  RSXREG(0x40053C) = 0;
  eieio(); eieio();
  RSXREG(0x400544) = 1024;
  eieio(); eieio();
  RSXREG(0x400540) = 0;
  eieio(); eieio();
  RSXREG(0x400548) = 768;
  eieio(); eieio();
  RSXREG(0x400560) = 0;
  eieio(); eieio();
  RSXREG(0x400568) = 0xFFFF;
  eieio(); eieio();
  RSXREG(0x400564) = 0;
  eieio(); eieio();
  RSXREG(0x40056C) = 0xFFFF;
  eieio(); eieio();
  RSXREG(0x400534) = 0;
  eieio(); eieio();
  RSXREG(0x400538) = 0;
  eieio(); eieio();
  RSXREG(0x400524) = 1431655682;
  eieio(); eieio();
  RSXREG(0x400528) = 1431655765;
  eieio(); eieio();
  RSXREG(0x40052C) = 1431655682;
  eieio(); eieio();
  RSXREG(0x400530) = 1431655765;
  eieio();
  return;
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;

void gddr5TransferFbToSysmem_RSX28(char *result, u32 count)
{
  int v2;
  long v3;
  int v4;
  long v5;
  int v6;
  unsigned int v7;
  long v8;
  long v9;
  long v10;

  v2 = *(u32 *)(result + 12);
  eieio();
  RSXREG(0x4000C0) = 6;
  eieio(); eieio();
  RSXREG(0x400304) = 0;
  eieio(); eieio();
  RSXREG(0x400144) = 0;
  eieio(); eieio();
  RSXREG(0x40032C) = 16791849;
  eieio(); eieio();
  RSXREG(0x400330) = 14633;
  eieio(); eieio();
  RSXREG(0x400148) = 33554489;
  eieio(); eieio();
  RSXREG(0x40014C) = 26119;
  eieio(); eieio();
  RSXREG(0x400150) = 16791841;
  eieio(); eieio();
  RSXREG(0x400154) = 26119;
  eieio(); eieio();
  RSXREG(0x400158) = 26120;
  eieio(); eieio();
  RSXREG(0x40015C) = 0;
  eieio(); eieio();
  RSXREG(0x401040) = 14625;
  eieio(); eieio();
  RSXREG(0x401044) = 12288;
  eieio(); eieio();
  RSXREG(0x401048) = 0xFFFFFFF;
  eieio(); eieio();
  RSXREG(0x40104C) = 2;
  eieio(); eieio();
  RSXREG(0x401050) = 147456;
  eieio(); eieio();
  RSXREG(0x401054) = 148352;
  eieio(); eieio();
  RSXREG(0x401058) = 147968;
  eieio(); eieio();
  RSXREG(0x40105C) = 0x1FFFFFF;
  eieio(); eieio();
  RSXREG(0x401060) = 1;
  eieio(); eieio();
  RSXREG(0x401080) = 26119;
  eieio(); eieio();
  RSXREG(0x401084) = 143360;
  eieio(); eieio();
  RSXREG(0x401088) = v2;
  eieio();
  eieio();
  RSXREG(0x40108C) = *(u64 *)(result + 80) & 0xFFFFF000 | 2;
  eieio(); eieio();
  RSXREG(0x401090) = 0;
  eieio(); eieio();
  RSXREG(0x401094) = 4096;
  eieio(); eieio();
  RSXREG(0x401098) = 4096;
  eieio(); eieio();
  RSXREG(0x40109C) = 33554383;
  eieio(); eieio();
  RSXREG(0x4010A0) = 1;
  eieio();
  v3 = *(u64 *)(result + 56);
  v4 = *(u32 *)(result + 32);
  v5 = 0x80000;
  v6 = *(u32 *)(result + 8);
  *(u16 *)(v3 + 30) = -1;
  while ( 1 )
  {
    eieio();
    if ( RSXREG(0x800010) > 0x23u )
      break;
    if ( --v5 == 0 )
LABEL_19:
      abend(((const char *)"TIMEOUT - gddr5WaitFreeCount_RSX28() "));
  }
  eieio();
  v7 = 0;
  RSXREG(0x80030C) = 0;
  eieio(); eieio();
  RSXREG(0x800310) = v4;
  eieio(); eieio();
  RSXREG(0x800314) = 4096;
  eieio(); eieio();
  RSXREG(0x800318) = 4096;
  eieio(); eieio();
  RSXREG(0x80031C) = 4096;
  eieio(); eieio();
  RSXREG(0x800320) = v6 - 1;
  eieio(); eieio();
  RSXREG(0x800324) = 257;
  eieio(); eieio();
  RSXREG(0x800328) = 0;
  eieio(); eieio();
  if ( RSXREG(0x400700) != 0 )
  {
    v8 = 0x80000;
    if ( *(u16 *)(v3 + 30) == 0xFFFF )
    {
      while ( 1 )
      {
        ++v7;
        eieio();
        if ( RSXREG(0x400700) == 0 || *(u16 *)(v3 + 30) != 0xFFFF )
          break;
        if ( --v8 == 0 )
          goto LABEL_11;
      }
      if ( v7 > 0x7FFFF )
LABEL_11:
        abend(((const char *)"TIMEOUT - gddr5TransferFbToSysmem_RSX28()"));
    }
  }
  v9 = 0x80000;
  while ( 1 )
  {
    eieio();
    if ( RSXREG(0x800010) > 0x7FFu )
      break;
    if ( --v9 == 0 )
      goto LABEL_19;
  }
  v10 = 0x80000;
  while ( 1 )
  {
    eieio();
    if ( RSXREG(0x400700) == 0 )
      break;
    if ( --v10 == 0 )
      abend(((const char *)"TIMEOUT - gddr5WaitIdle_RSX28()"));
  }
  return;
}

struct gddr5_transfer {
    u32 m_fb_start;
    u32 m_fb_window;
    u32 m_line_count;
    u32 m_fb_end;
    u32 m_16[2];
    u32 m_24;
    u32 m_28;
    u32 m_offset_out;
    u32 m_36;
    u64 m_data;
    u64 m_buffer_start;
    u64 m_notifier;
    u64 m_buffer;
    u64 m_72;
    u64 m_io_address;
};

void rsx28_gddr5_train()
{
  int v1;
  int * v2;
  int * v3;
  unsigned int * v4;
  unsigned int * v5;
  unsigned int v6;
  int v7;
  int v8;
  int v9;
  int v10;
  unsigned int v11;
  int v12;
  int v14;
  unsigned int v15;
  int v16;
  long v17;
  long v18;
  long v19;
  u8 * v20;
  long v21;
  long i;
  int v23;
  long v24;
  short j;
  long v26;
  long v27;
  long v28;
  long v30;
  long v32;
  long v33;
  long v34;
  long v35;
  long v37;
  u32 * v38;
  u32 * v39;
  u32 * v40;
  int v41;
  long k;
  long v43;
  long v44;
  long v45;
  long v46;
  unsigned int v47;
  unsigned int v48;
  long v49;
  long v50;
  long v51;
  long v52;
  long v53;
  u32 * v54;
  long v55;
  long m;
  long v57;
  char * v58;
  long v59;
  bool v60;
  long v61;
  long v62;
  unsigned int v63;
  long v64;
  int v65;
  long v66;
  long n;
  long v68;
  long v70;
  char v71;
  long v72;
  u32 * v73;
  u32 * v74;
  int v75;
  int v76;
  long v77;
  long ii;
  u32 * v79;
  long v80;
  long v81;
  long jj;
  long v83;
  u32 * v84;
  long v85;
  unsigned int v86;
  long v87;
  long v88;
  long v89;
  u32 * v90;
  long v91;
  long v92;
  unsigned int v93;
  int v94;
  unsigned int v95;
  unsigned int v96;
  long v97;
  long v98;
  long v99;
  u8 * v100;
  long v101;
  long kk;
  int v103;
  long v104;
  long v105;
  long v106;
  long v107;
  unsigned int v108;
  unsigned int v109;
  long v110;
  long v111;
  long v112;
  u8 * v113;
  long v114;
  long mm;
  int v116;
  long v117;
  short nn;
  long v119;
  long v120;
  long v121;
  long v122;
  long v123;
  u32 * v124;
  long v125;
  long v126;
  int v127;
  int v128;
  int v129;
  long v130;
  long v131;
  long v132;
  long v133;
  long v134;
  unsigned int v135;
  long v136;
  unsigned int v137;
  long v138;
  long v139;
  long v140;
  long v141;
  long v142;
  long v143;
  u32 * v144;
  long v145;
  long i1;
  long v147;
  char * v148;
  long v149;
  long v150;
  unsigned int v151;
  long v152;
  int v153;
  long v154;
  long v155;
  long v156;
  long v157;
  long v159;
  long v160;
  u32 * v161;
  u32 * v162;
  int v163;
  long v164;
  long i2;
  u32 * v166;
  u32 * v167;
  long i3;
  int v169;
  long v170;
  long v171;
  char * v172;
  unsigned int v173;
  long v174;
  long v175;
  long v176;
  u32 * v177;
  stockpile *v179;
  int v181;
  u32 v183[2];
  char v184[8];
  gddr5_transfer t;
  u64 v197[16];
  u32 v198[192];

  v1 = *((u32 *)g_35c3f4);
  v2 = ((int *)g_35c400);
  v3 = ((int *)g_35c3f8);
  if ( v1 != -1 )
  {
    *v2 = v1;
    *v3 = v1;
  }
  v4 = ((unsigned int *)g_35c3fc);
  v5 = ((unsigned int *)g_35c404);
  v6 = 0x380u / *v2 + 1;
  *v4 = 0x380u / *v3 + 1;
  *v5 = v6;
  eieio();
  v7 = RSXREG(0x200);
  eieio();
  RSXREG(0x200) = __ROL4__(
                            __ROR4__(__ROL4__(__ROR4__(RSXREG(0x200), 9) & 0x7FFFFFFF, 9) | 0x100, 13)
                          & 0x7FFFFFFF,
                            13)
                        | 0x1000;
  eieio();
  memset_stub(&t, 0, 88);
  eieio();
  v8 = RSXREG(0x100228);
  eieio();
  RSXREG(0x100228) = __ROL4__(__ROR4__(RSXREG(0x100228), 13) & 0x7FFFFFF, 13) | 0x1500;
  eieio(); eieio();
  RSXREG(0x400080) = 0;
  eieio(); eieio();
  RSXREG(0x400084) = 1074825152;
  eieio(); eieio();
  RSXREG(0x40008C) = -522551215;
  eieio(); eieio();
  RSXREG(0x400090) = 0x8000;
  eieio(); eieio();
  RSXREG(0x400610) = 12467295;
  eieio(); eieio();
  RSXREG(0x4000B0) = 0;
  eieio(); eieio();
  RSXREG(0x400DF0) = 1124098929;
  eieio(); eieio();
  RSXREG(0x4069F0) = 1124098929;
  eieio(); eieio();
  RSXREG(0x400DF4) = 21270528;
  eieio(); eieio();
  RSXREG(0x4069F4) = 21270528;
  eieio(); eieio();
  RSXREG(0x400B38) = 805304320;
  eieio(); eieio();
  RSXREG(0x2500) = 0;
  eieio(); eieio();
  eieio(); eieio();
  eieio(); eieio();
  RSXREG(0x3254) = 0;
  eieio(); eieio();
  RSXREG(0x2040) = 255;
  eieio(); eieio();
  RSXREG(0x3258) = 0;
  eieio(); eieio();
  RSXREG(0x3220) = 256;
  eieio(); eieio();
  RSXREG(0x3240) = 0;
  eieio(); eieio();
  RSXREG(0x3244) = 0;
  eieio(); eieio();
  RSXREG(0x3248) = 0;
  eieio(); eieio();
  RSXREG(0x322C) = 0;
  eieio(); eieio();
  RSXREG(0x32A0) = 0;
  eieio(); eieio();
  RSXREG(0x3228) = 0;
  eieio(); eieio();
  RSXREG(0x2058) = 1;
  eieio(); eieio();
  RSXREG(0x3224) = 0;
  eieio(); eieio();
  RSXREG(0x3268) = 0;
  eieio(); eieio();
  RSXREG(0x3264) = 0;
  eieio(); eieio();
  RSXREG(0x3260) = 0;
  eieio(); eieio();
  RSXREG(0x326C) = 0;
  eieio(); eieio();
  RSXREG(0x324C) = 0;
  eieio(); eieio();
  RSXREG(0x32E4) = 0;
  eieio(); eieio();
  RSXREG(0x32E8) = 0;
  eieio(); eieio();
  RSXREG(0x2088) = 0;
  eieio(); eieio();
  RSXREG(0x3300) = 0;
  eieio(); eieio();
  RSXREG(0x3270) = 0;
  eieio(); eieio();
  RSXREG(0x3210) = 0;
  eieio(); eieio();
  RSXREG(0x3230) = 0;
  eieio(); eieio();
  RSXREG(0x204C) = 0x1FFFF;
  eieio(); eieio();
  RSXREG(0x2100) = -1;
  eieio(); eieio();
  RSXREG(0x2140) = 24973585;
  eieio(); eieio();
  RSXREG(0x2504) = 0;
  eieio(); eieio();
  RSXREG(0x250C) = -1;
  eieio(); eieio();
  RSXREG(0x3280) = 1;
  eieio(); eieio();
  RSXREG(0x3204) = 0;
  eieio(); eieio();
  RSXREG(0x3250) = 1;
  eieio(); eieio();
  RSXREG(0x3200) = 1;
  eieio(); eieio();
  v9 = RSXREG(0x100200);
  eieio();
  RSXREG(0x100200) = __ROL4__(__ROR4__(RSXREG(0x100200), 7) & 0x7FFFFFFF, 7);
  eieio(); eieio();
  RSXREG(0x100210) = 0;
  eieio(); eieio();
  v10 = RSXREG(0x100080);
  eieio();
  RSXREG(0x100080) = __ROL4__(__ROR4__(RSXREG(0x100080), 9) & 0x7FFFFFFF, 9) | 0x100;
  eieio();
  v11 = *v4;
  v12 = *v3;
  rsx28_graph_init(256);
  v14 = 0;
  v15 = 0;
  v16 = 0;
  while ( 1 )
  {
    v17 = 524289;
    while ( --v17 != 0 )
    {
      eieio();
      v183[0] = RSXREG(0x800010);
      if ( RSXREG(0x800010) > 0x7FFu )
        goto LABEL_7;
      ++v14;
    }
    if ( v14 == 0x80000 )
      goto LABEL_12;
LABEL_7:
    v18 = 0x80000;
    while ( 1 )
    {
      eieio();
      if ( RSXREG(0x400700) == 0 )
        break;
      if ( --v18 == 0 )
LABEL_10:
        abend(((const char *)"TIMEOUT - gddr5WaitIdle_RSX28()"));
    }
    eieio();
    RSXREG(0x400B10) = RSXREG(0x400703);
    eieio(); eieio();
    RSXREG(0x400B14) = RSXREG(0x400703);
    eieio();
    v19 = ((u64)g_3bd3d0);
    v20 = (u8 *)(260L * v15 + v19);
    v21 = 0x28000400A00L;
    for ( i = 64; i != 0; --i )
    {
      v23 = v20[1] | (*v20 << 8);
      eieio();
      *(u32 *)v21 = (8 * v23) & 0xF8 | (32 * v23) & 0xFC00 | (v23 << 8) & 0xF80000;
      eieio();
      v20 += 2;
      v21 += 4;
    }
    eieio();
    RSXREG(0x400B20) = 17;
    eieio();
    if ( v11 != 0 )
    {
      v24 = 0;
      for ( j = 0; ; j += v12 )
      {
        eieio();
        RSXREG(0x100AA4) = j & 0x3F | 0x5000 | j & 0x3C0;
        eieio();
        v26 = 0x80000;
        while ( 1 )
        {
          eieio();
          v183[0] = RSXREG(0x800010);
          if ( RSXREG(0x800010) > 0xFu )
            break;
          if ( --v26 == 0 )
            goto LABEL_12;
        }
        eieio();
        RSXREG(0x8003FC) = -559038737;
        eieio(); eieio();
        RSXREG(0x800400) = v16;
        eieio(); eieio();
        RSXREG(0x800404) = 8388610;
        eieio();
        v16 += 2;
        v27 = 0x80000;
        while ( 1 )
        {
          eieio();
          v183[0] = RSXREG(0x800010);
          if ( RSXREG(0x800010) > 0x7FFu )
            break;
          if ( --v27 == 0 )
            goto LABEL_12;
        }
        v28 = 0x80000;
        while ( 1 )
        {
          eieio();
          if ( RSXREG(0x400700) == 0 )
            break;
          if ( --v28 == 0 )
            abend(((const char *)"TIMEOUT - gddr5WaitIdle_RSX28()"));
        }
        if ( v11 == (u32)++v24 )
          break;
      }
    }
    if ( ++v15 > 3 )
      break;
    v14 = 0;
  }
  eieio();
  RSXREG(0x100AA4) = 0;
  eieio();
  t.m_24 = 0;
  t.m_fb_start = v16 << 8;
  t.m_fb_window = v16 << 8;
  if ( ((v16 << 8) & 0xF00) != 0 )
    t.m_fb_window = ((v16 << 8) + 4096) & 0xFFFFF000;
  t.m_fb_end = t.m_fb_window + 4095;
  t.m_line_count = (t.m_fb_window + 4096) >> 12;
  t.m_fb_window += 4096;
    v30 = cpu_page_pool(cpu_id());
  t.m_buffer = (long)((stockpile *)v30)->allocate(20);
  allocate_io_segment_at(805306368, 0x100000, 0, 0x100000, 20, (u64 *)v184);
  t.m_io_address = 805306368;
  put_iopte_real(0, 805306368, t.m_buffer, 1, 0xE000000000000800L);
  v32 = t.m_buffer;
  v33 = 0;
  v34 = 1024;
  t.m_buffer_start = t.m_buffer;
  do
  {
    *(u32 *)(v33 + v32) = -1161905474;
    v33 += 4;
    --v34;
  }
  while ( v34 != 0 );
  v35 = ((u64)g_364904);
  t.m_28 = 0;
  t.m_offset_out = 4096;
  t.m_data = v32 + 4096;
  t.m_notifier = v32;
  memset_stub(v35, 0, 7176);
  v37 = ((u64)g_368114);
  memset_stub(v37, 0, 96);
  v38 = ((u32 *)g_3bd450);
  v39 = v38 + 260;
  do
  {
    v40 = v38 - 32;
    if ( *v38 == 0 )
    {
      memcpy_stub(v38 + 1, v40, 128);
      *v38 = 1;
    }
    v38 += 65;
  }
  while ( v39 != v38 );
  v41 = 0;
  for ( k = 0x80000; k != 0; --k )
  {
    eieio();
    v183[0] = RSXREG(0x800010);
    if ( RSXREG(0x800010) > 0x7FFu )
      goto LABEL_44;
    ++v41;
  }
  if ( v41 == 0x80000 )
LABEL_12:
    abend(((const char *)"TIMEOUT - gddr5WaitFreeCount_RSX28() "));
LABEL_44:
  v43 = 0x80000;
  while ( 1 )
  {
    eieio();
    if ( RSXREG(0x400700) == 0 )
      break;
    if ( --v43 == 0 )
      goto LABEL_10;
  }
  gddr5TransferFbToSysmem_RSX28((char *)&t, v40);
  v46 = v19;
  v47 = *v4;
  v49 = t.m_data;
  v50 = v19 + 1040;
  v48 = 0;
  do
  {
    v51 = 0;
    v52 = 0;
    while ( 1 )
    {
      while ( (unsigned int)v51 < v47 )
      {
        LODWORD(v45) = (u32)v51 << 6;
        v53 = 0;
        v197[0] = 0;
        do
        {
          v54 = (u32 *)(v46 + 132);
          v55 = 0;
          for ( m = 32; m != 0; --m )
          {
            LODWORD(v44) = (unsigned int)(v45 + v55) >> 5;
            v57 = v44 + v52;
            v58 = (char *)v183 + ((v45 + v55) & 4);
            LODWORD(v57) = 32 * v57;
            v59 = v57 + v45 + v55++;
            v44 = (4 * v59) & 0x3FFFFFFFCL;
            *((u32 *)v58 + 26) |= *(u32 *)(v49 + v48 + v44) ^ *v54++;
          }
          v45 += 32;
          v60 = (u32)v53++ != 1;
        }
        while ( v60 );
        v61 = (4 * v51++) & 0x3FFFFFFFCL;
        v62 = 3588L * (unsigned int)v52 + v35;
        v44 = *(unsigned int *)(v61 + v62);
        *(u32 *)(v61 + v62) = WORD1(v197[0])
                               | HIWORD(HIDWORD(v197[0]))
                               | (LODWORD(v197[0]) << 16)
                               | v197[0] & 0xFFFF0000
                               | v44;
      }
      if ( (unsigned int)++v52 > 1 )
        break;
      v51 = 0;
    }
    v46 += 260;
    v48 += v47 << 9;
  }
  while ( v46 != v50 );
  v63 = *v4;
  v64 = v35;
  v65 = *v3;
  v66 = v37;
  for ( n = 0; n != 2; ++n )
  {
    memset_stub(v198, 0, 768);
    if ( v63 != 0 )
    {
      v70 = 0;
      do
      {
        v71 = 0;
        v72 = 32;
        v73 = v198 + 5;
        v74 = v198;
        v75 = *(u32 *)(v64 + ((4 * v70) & 0x3FFFFFFFCL));
        do
        {
          if ( ((1 << v71) & v75) != 0 )
          {
            v74[1] = 0;
          }
          else
          {
            v68 = (unsigned int)v74[1];
            ++*v73;
            if ( (u32)v68 == 0 )
              ++*(v73 - 1);
            v76 = v74[3];
            *v74 = v70;
            v74[1] = v68 + 1;
            if ( v76 < (int)v68 + 1 )
            {
              v74[3] = v68 + 1;
              v74[2] = v70;
            }
          }
          ++v71;
          v74 += 6;
          v73 += 6;
          --v72;
        }
        while ( v72 != 0 );
        ++v70;
      }
      while ( v63 != (u32)v70 );
    }
    LODWORD(v68) = 32 * n;
    v77 = 0;
    for ( ii = 32; ii != 0; --ii )
    {
      v79 = &v198[3 * *(unsigned int *)(((4 * v68) & 0x3FFFFFFFCL) + ((u64)g_3290e8))];
      if ( v79[4] != 0 )
        *(u32 *)((char *)v197 + v77) = v65 * v79[2] - ((unsigned int)(v65 * (v79[3] - 1)) >> 1);
      ++v68;
      v77 += 4;
    }
    v80 = 0;
    v81 = 0;
    for ( jj = 4; jj != 0; --jj )
    {
      v83 = v66 + v81;
      v84 = (u32 *)((char *)v197 + ((32 * v80++) & 0x3FFFFFFE0L));
      *(u32 *)(v81 + v66) = (v84[1] << 10) | (v84[2] << 20) | *v84;
      v81 += 12;
      *(u32 *)(v83 + 4) = (v84[4] << 20) | v84[3];
      *(u32 *)(v83 + 8) = (v84[6] << 10) | (v84[7] << 20) | v84[5];
    }
    v66 += 48;
    v64 += 3588;
  }
  v85 = ((u64)g_368144);
  v86 = 0;
  v87 = 1052240;
  do
  {
    v88 = v87;
    v89 = 0;
    v90 = (u32 *)(12L * v86 + v37);
    do
    {
      eieio();
      *(u32 *)((unsigned int)v88 + 0x28000000000L) = *v90;
      eieio();
      v91 = v85;
      v92 = 48 - v85;
      eieio();
      *(u32 *)((unsigned int)(v88 + 4) + 0x28000000000L) = v90[12];
      eieio();
      v88 += 8;
      ++v90;
      v60 = (u32)v89++ != 2;
    }
    while ( v60 );
    v87 += 24;
    ++v86;
  }
  while ( (u32)v87 != 1052336 );
  v93 = *v5;
  v94 = *v2;
  rsx28_graph_init(256);
  eieio();
  RSXREG(0x100AA4) = 4096;
  eieio();
  v95 = 0;
  v96 = 0;
  v97 = 0;
  while ( 1 )
  {
    while ( v95 <= 0x7FFFF )
    {
      eieio();
      ++v95;
      v183[0] = RSXREG(0x800010);
      if ( RSXREG(0x800010) > 0x7FFu )
        goto LABEL_88;
    }
    if ( v95 == 0x80000 )
      goto LABEL_12;
LABEL_88:
    v98 = 0x80000;
    while ( 1 )
    {
      eieio();
      if ( RSXREG(0x400700) == 0 )
        break;
      if ( --v98 == 0 )
        goto LABEL_10;
    }
    eieio();
    RSXREG(0x400B10) = RSXREG(0x400703);
    eieio(); eieio();
    RSXREG(0x400B14) = RSXREG(0x400703);
    eieio();
    v99 = ((u64)g_3bd7e0);
    v100 = (u8 *)(260L * v96 + v99);
    v101 = 0x28000400A00L;
    for ( kk = 64; kk != 0; --kk )
    {
      v103 = v100[1] | (*v100 << 8);
      eieio();
      *(u32 *)v101 = (8 * v103) & 0xF8 | (32 * v103) & 0xFC00 | (v103 << 8) & 0xF80000;
      eieio();
      v100 += 2;
      v101 += 4;
    }
    eieio();
    RSXREG(0x400B20) = 17;
    eieio();
    if ( v93 != 0 )
    {
      v104 = 0;
      do
      {
        v105 = 0x80000;
        while ( 1 )
        {
          eieio();
          v183[0] = RSXREG(0x800010);
          if ( RSXREG(0x800010) > 0xFu )
            break;
          if ( --v105 == 0 )
            goto LABEL_12;
        }
        eieio();
        RSXREG(0x8003FC) = -559038737;
        eieio(); eieio();
        RSXREG(0x800400) = v97;
        eieio(); eieio();
        RSXREG(0x800404) = 8388610;
        eieio();
        ++v104;
        v97 += 2;
      }
      while ( v93 != (u32)v104 );
    }
    if ( ++v96 > 3 )
      break;
    v95 = 0;
  }
  v106 = 0x80000;
  while ( 1 )
  {
    eieio();
    v183[0] = RSXREG(0x800010);
    if ( RSXREG(0x800010) > 0x7FFu )
      break;
    if ( --v106 == 0 )
      goto LABEL_12;
  }
  v107 = 0x80000;
  while ( 1 )
  {
    eieio();
    if ( RSXREG(0x400700) == 0 )
      break;
    if ( --v107 == 0 )
      goto LABEL_10;
  }
  eieio();
  RSXREG(0x100AA4) = RSXREG(0x400703);
  eieio();
  v108 = 0;
  v109 = 0;
  v110 = 0;
  while ( 1 )
  {
    if ( v108 > 0x7FFFF )
    {
      if ( v108 == 0x80000 )
        goto LABEL_12;
    }
    else
    {
      eieio();
      ++v108;
      v183[0] = RSXREG(0x800010);
      if ( RSXREG(0x800010) <= 0x7FFu )
        continue;
    }
    v111 = 0x80000;
    while ( 1 )
    {
      eieio();
      if ( RSXREG(0x400700) == 0 )
        break;
      if ( --v111 == 0 )
        goto LABEL_10;
    }
    eieio();
    RSXREG(0x400B10) = RSXREG(0x400703);
    eieio(); eieio();
    RSXREG(0x400B14) = RSXREG(0x400703);
    eieio();
    v112 = ((u64)g_3bdbf0);
    v113 = (u8 *)(260L * v109 + v112);
    v114 = 0x28000400A00L;
    for ( mm = 64; mm != 0; --mm )
    {
      v116 = v113[1] | (*v113 << 8);
      eieio();
      *(u32 *)v114 = (8 * v116) & 0xF8 | (32 * v116) & 0xFC00 | (v116 << 8) & 0xF80000;
      eieio();
      v113 += 2;
      v114 += 4;
    }
    eieio();
    RSXREG(0x400B20) = 17;
    eieio();
    if ( v93 != 0 )
    {
      v117 = 0;
      for ( nn = 0; ; nn += v94 )
      {
        eieio();
        RSXREG(0x100AA4) = nn & 0x3F | 0xA000 | nn & 0x3C0;
        eieio();
        v119 = 0x80000;
        while ( 1 )
        {
          eieio();
          v183[0] = RSXREG(0x800010);
          if ( RSXREG(0x800010) > 0xFu )
            break;
          if ( --v119 == 0 )
            goto LABEL_12;
        }
        eieio();
        RSXREG(0x8003FC) = -559038737;
        eieio(); eieio();
        RSXREG(0x800400) = v110;
        eieio(); eieio();
        RSXREG(0x800404) = 8388610;
        eieio();
        v110 += 2;
        v120 = 0x80000;
        while ( 1 )
        {
          eieio();
          v183[0] = RSXREG(0x800010);
          if ( RSXREG(0x800010) > 0x7FFu )
            break;
          if ( --v120 == 0 )
            goto LABEL_12;
        }
        v131 = 0x80000;
        while ( 1 )
        {
          eieio();
          if ( RSXREG(0x400700) == 0 )
            break;
          if ( --v131 == 0 )
            goto LABEL_10;
        }
        if ( v93 == (u32)++v117 )
          break;
      }
    }
    if ( ++v109 > 3 )
      break;
    v108 = 0;
  }
  eieio();
  RSXREG(0x100AA4) = 0;
  eieio();
  v121 = ((u64)g_36650c);
  v122 = v99;
  memset_stub(v121, 0, 7176);
  v123 = v112;
  v124 = (u32 *)(v112 + 128);
  do
  {
    v125 = 0;
    v126 = 0;
    do
    {
      v127 = *(u32 *)(v122 + v126);
      v128 = *(u32 *)(v123 + v126);
      v129 = 255;
      v130 = 4;
      while ( 1 )
      {
        if ( (((((int)((v125 & 4) - 1) >> 31) & 0xCFCFCFD0) + 1077952576) & v129 & v128) == 0 )
          v127 = v127 & ~v129 | v129 & v128;
        if ( --v130 == 0 )
          break;
        v129 <<= 8;
      }
      ++v125;
      *(u32 *)(v123 + 132 + v126) = v127;
      v126 += 4;
    }
    while ( v125 != 32 );
    v123 += 260;
    *v124 = 1;
    v122 += 260;
    v124 += 65;
  }
  while ( v123 != v112 + 1040 );
  v132 = 0x80000;
  while ( 1 )
  {
    eieio();
    v183[0] = RSXREG(0x800010);
    if ( RSXREG(0x800010) > 0x7FFu )
      break;
    if ( --v132 == 0 )
      goto LABEL_12;
  }
  v133 = 0x80000;
  while ( 1 )
  {
    eieio();
    if ( RSXREG(0x400700) == 0 )
      break;
    if ( --v133 == 0 )
      goto LABEL_10;
  }
  v134 = v112;
  v135 = 0;
  gddr5TransferFbToSysmem_RSX28((char *)&t, 32);
  v137 = *v5;
  v139 = v112 + 1040;
  v138 = t.m_data;
  do
  {
    v140 = 0;
    v141 = 0;
    while ( 1 )
    {
      while ( (unsigned int)v140 < v137 )
      {
        LODWORD(v136) = (u32)v140 << 6;
        v142 = 0;
        v197[0] = 0;
        do
        {
          HIDWORD(v143) = 0;
          v144 = (u32 *)(v134 + 132);
          v145 = 0;
          for ( i1 = 32; i1 != 0; --i1 )
          {
            LODWORD(v143) = (unsigned int)(v136 + v145) >> 5;
            v147 = v143 + v141;
            v148 = (char *)v183 + ((v136 + v145) & 4);
            LODWORD(v147) = 32 * v147;
            v149 = v147 + v136 + v145++;
            v143 = (4 * v149) & 0x3FFFFFFFCL;
            *((u32 *)v148 + 26) |= *(u32 *)(v138 + v135 + v143) ^ *v144++;
          }
          v136 += 32;
          v60 = (u32)v142++ != 1;
        }
        while ( v60 );
        v150 = (4 * v140++) & 0x3FFFFFFFCL;
        *(u32 *)(v150 + 3588L * (unsigned int)v141 + v121) |= WORD1(v197[0])
                                                                | HIWORD(HIDWORD(v197[0]))
                                                                | (LODWORD(v197[0]) << 16)
                                                                | v197[0] & 0xFFFF0000;
      }
      if ( (unsigned int)++v141 > 1 )
        break;
      v140 = 0;
    }
    v134 += 260;
    v135 += v137 << 9;
  }
  while ( v134 != v139 );
  v151 = *v5;
  v152 = v121;
  v153 = *v2;
  v154 = 0;
  v155 = v37;
  do
  {
    memset_stub(v198, 0, 768);
    if ( v151 != 0 )
    {
      v159 = 0;
      do
      {
        v157 = 0;
        v160 = 32;
        v161 = (v198 + 5);
        v162 = v198;
        v163 = *(u32 *)(v152 + ((4 * v159) & 0x3FFFFFFFCL));
        do
        {
          if ( ((1 << v157) & v163) != 0 )
          {
            v162[1] = 0;
          }
          else
          {
            v156 = (unsigned int)v162[1];
            ++*v161;
            if ( (u32)v156 == 0 )
              ++*(v161 - 1);
            v181 = v162[3];
            *v162 = v159;
            v162[1] = v156 + 1;
            if ( v181 < (int)v156 + 1 )
            {
              v162[3] = v156 + 1;
              v162[2] = v159;
            }
          }
          ++v157;
          v162 += 6;
          v161 += 6;
          --v160;
        }
        while ( v160 != 0 );
        ++v159;
      }
      while ( v151 != (u32)v159 );
    }
    LODWORD(v156) = 32 * v154;
    v164 = 0;
    for ( i2 = 32; i2 != 0; --i2 )
    {
      v166 = &v198[3 * *(unsigned int *)(((4 * v156) & 0x3FFFFFFFCL) + ((u64)g_3290e8))];
      if ( v166[4] != 0 )
        *(u32 *)((char *)v197 + v164) = v153 * v166[2] - ((unsigned int)(v153 * (v166[3] - 1)) >> 1);
      ++v156;
      v164 += 4;
    }
    v167 = (u32 *)(v155 + 4);
    for ( i3 = 0; i3 != 4; ++i3 )
    {
      v169 = 0;
      v170 = 8;
      v171 = 0;
      do
      {
        LODWORD(v157) = 8 * i3;
        v172 = (char *)v183 + ((4 * (v157 + v171++)) & 0x3FFFFFFFCL);
        v169 += *((u32 *)v172 + 26);
        --v170;
      }
      while ( v170 != 0 );
      *v167 |= (v169 << 7) & 0xFFFFFC00;
      v167 += 3;
    }
    ++v154;
    v155 += 48;
    v152 += 3588;
  }
  while ( v154 != 2 );
  v173 = 0;
  v174 = 1052240;
  do
  {
    v175 = v174;
    v176 = 0;
    v177 = (u32 *)(12L * v173 + v37);
    do
    {
      eieio();
      *(u32 *)((unsigned int)v175 + 0x28000000000L) = *v177;
      eieio();
      eieio();
      *(u32 *)((unsigned int)(v175 + 4) + 0x28000000000L) = *(u32 *)((char *)v177 + v91 + v92);
      eieio();
      v175 += 8;
      ++v177;
      v60 = (u32)v176++ != 2;
    }
    while ( v60 );
    v174 += 24;
    ++v173;
  }
  while ( (u32)v174 != 1052336 );
  eieio();
  RSXREG(0x100200) = v9;
  eieio(); eieio();
  RSXREG(0x100210) = 0x80000000;
  eieio(); eieio();
  RSXREG(0x100080) = v10;
  eieio(); eieio();
  RSXREG(0x200) = v7;
  eieio(); eieio();
  RSXREG(0x100228) = v8;
  eieio();
  release_io_segment(0, 0x30000000u, 0, 0);
    v179 = cpu_page_pool(cpu_id());
  v179->add_region(t.m_buffer, 20);
}
