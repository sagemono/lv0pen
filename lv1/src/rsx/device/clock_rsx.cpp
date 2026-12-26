#include "rsx_driver.h"

#define RSX_FILE "device/clock_rsx.cc"

extern const char *const rsx_clock_names[];

void sub_217258(u32 us);

const char *rsx_clock_rsx::name()
{
    switch (m_kind) {
    case 0 ... 9:
        return rsx_clock_names[m_kind];
    default:
        return "Invalid";
    }
}

void rsx_clock_rsx::v7()
{
}

void rsx_clock_rsx::read_pll()
{
    switch (m_kind) {
    case 1:
    case 5:
        break;
    default:
        RSX_ASSERT(0, 125);
    }
    u32 pll = *(u32 *)((u64)m_pll + (u64)g_rsx_regs.base);
    u32 coef = *(u32 *)(g_rsx_regs.base + m_coef);
    if ((pll >> 10) & 1) {
        m_hz = 100000000;
        return;
    }
    u32 n = (coef >> 8) & 0xFF;
    u32 m = coef & 0xFF;
    u32 p = (pll >> 16) & 7;
    m_n = n;
    m_m = m;
    m_p = p;
    m_hz = 100000000UL * n / m / (1 << p);
}

u32 rsx_clock_rsx::frequency()
{
    read_pll();
    return m_hz;
}

void rsx_clock_rsx::set_source(u32)
{
    RSX_ASSERT(0, 93);
}

struct rsx_pll {
    u32 id;
    u32 ref;
    u32 pll;
    u32 coef;
    u32 pad;
};

rsx_clock_rsx::rsx_clock_rsx(u32 kind, u32 id)
{
    static rsx_pll plls[3] = { { 1, 2 }, { 0, 6 }, { 3 } };
    static u8 plls_set;
    if (!plls_set) {
        plls[0].pll = 0x4028;
        plls[0].coef = 0x402C;
        plls[1].pll = 0x4010;
        plls[1].coef = 0x4014;
        plls[2].coef = 0;
        plls[2].pll = 0;
        plls_set = true;
    }
    m_kind = kind;
    m_id = id;
    m_ref = 0;
    u32 i;
    for (i = 0; i < 3; i++)
        if (plls[i].id == m_id)
            break;
    RSX_ASSERT(i < 3, 58);
    m_ref = plls[i].ref;
    m_pll = plls[i].pll;
    m_coef = plls[i].coef;
}

void rsx_clock_rsx::bypass()
{
    switch (m_kind) {
    case 1:
        rsx_wr32(0x4028, rsx_rd32(0x4028) | 0x400);
        break;
    case 5:
        rsx_wr32(0x4010, rsx_rd32(0x4010) & 0xFF08FFFF);
        rsx_eieio();
        break;
    default:
        RSX_ASSERT(0, 171);
    }
    sub_217258(5000);
}

void rsx_clock_rsx::set_frequency(u32)
{
    RSX_ASSERT(0, 137);
}
