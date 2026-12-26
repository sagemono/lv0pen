#define RSX_MASTER_UNIT
#include "rsx_driver.h"
#include "iosys_raw.h"

#define RSX_FILE "device/master.cc"

static inline void pmc_wr32(u64 off, u32 v)
{
    rsx_wr32(off, v);
    __asm__ volatile("" ::: "memory");
}

template <int LO, int W> static inline void pmc_set(u64 off, u32 v)
{
    union {
        u32 raw;
        rsx_bits<LO, W> b;
    } u;
    u.raw = rsx_rd32(off);
    u.b.f = v;
    pmc_wr32(off, u.raw);
}

void rsx_master::setup()
{
    u64 rdcy = ~0UL;
    loader_param_table *t = loader_params();
    RSX_ASSERT(t != 0, 61);
    loader_param_get(t, "rsx.rdcy.2", &rdcy);
    u64 redundancy = rdcy;
    rsx_wr32(0x200, ~0U);
    pmc_wr32(0x1098, rsx_rd32(0x1098) | 0x20);
    pmc_wr32(0x1098, rsx_rd32(0x1098) | 0x40);
    pmc_set<28, 4>(0x1098, 2);
    pmc_set<28, 2>(0x1580, 0);
    RSX_ASSERT((rsx_rd32(0x1580) & 0x30000000) == 0, 82);
    if (redundancy >> 56) {
        pmc_set<0, 2>(0x1588, 1);
        pmc_set<2, 2>(0x1588, 1);
        pmc_set<4, 2>(0x1588, 1);
        pmc_set<0, 2>(0x1590, 1);
    } else {
        pmc_set<0, 2>(0x1588, 0);
        pmc_set<2, 2>(0x1588, 0);
        pmc_set<4, 2>(0x1588, 0);
        pmc_set<0, 2>(0x1590, 0);
    }
    pmc_set<8, 2>(0x1588, 0);
    pmc_set<10, 2>(0x1588, 0);
    pmc_set<12, 2>(0x1588, 0);
    pmc_set<14, 2>(0x1588, 0);
    pmc_set<16, 2>(0x1588, 0);
    pmc_set<18, 2>(0x1588, 0);
    pmc_set<20, 2>(0x1588, 0);
    pmc_set<22, 2>(0x1588, 0);
    pmc_set<24, 2>(0x1588, 0);
    pmc_set<26, 2>(0x1588, 0);
    pmc_set<28, 2>(0x1588, 0);
    pmc_set<30, 2>(0x1588, 0);
    pmc_set<0, 2>(0x158C, 0);
    pmc_set<16, 4>(0x158C, 4);
    pmc_set<20, 10>(0x158C, 4);
    pmc_set<0, 4>(0x1530, 7);
    pmc_set<0, 2>(0x140, 1);
}

rsx_master::rsx_master()
{
    setup();
}

void rsx_master::fini()
{
    char *regs = g_rsx_regs.base;
    volatile u32 *p = (volatile u32 *)(regs + 0x8A000);
    for (int i = 0; i < 21; i++)
        *p++ = 0;
    rsx_wr32(0x140, rsx_rd32(0x140) & ~3);
}

void rsx_master::set_lpar(u64)
{
    rsx_get_device()->m_fifo->pause();
    rsx_get_device()->m_graph->wait_idle();
    rsx_set<0, 2>(0x1588, 0);
    rsx_set<2, 2>(0x1588, 0);
    rsx_set<4, 2>(0x1588, 0);
    rsx_set<0, 2>(0x1590, 0);
    rsx_get_device()->m_fifo->resume();
}
