#include "rsx_driver.h"

#define RSX_FILE "device/fb.cc"

rsx_fb::~rsx_fb()
{
}

static inline void set_banks(char *regs, u32 banks)
{
    rsx_eieio();
    volatile u32 *r = (volatile u32 *)(regs + 0x88304);
    u32 v = (*r & ~3) | banks;
    rsx_eieio();
    *r = v;
}

void rsx_fb::setup()
{
    rsx_wr32(0x100084, rsx_rd32(0x100084) & ~0x20);
    rsx_wr32(0x100080, rsx_rd32(0x100080) | 0x8000000);
    rsx_wr32(0x100330, 0xCCCC5044);
    rsx_eieio();
    char *regs = g_rsx_regs.base;
    volatile u32 *fb = (volatile u32 *)(regs + 0x100000);
    fb[203] = 0xFFFF18FF;
    rsx_eieio();
    fb[202] = 0x08030114;
    rsx_eieio();
    fb[212] = 0x440A;
    rsx_eieio();
    u32 timing = (fb[207] & 0x80FF) | 0x41200;
    rsx_eieio();
    fb[207] = timing;
    rsx_eieio();
    fb[208] = 507;
    rsx_eieio();
    fb[209] = 0;
    rsx_eieio();
    fb[210] = 0;
    rsx_eieio();
    fb[206] = 10;
    rsx_eieio();
    fb[205] = 0x33332022;
    rsx_eieio();
    fb[213] = 0x806;
    switch (m_vram_size >> 20) {
    case 128:
        set_banks(regs, 1);
        break;
    case 256:
        set_banks(regs, 2);
        break;
    case 64:
        set_banks(regs, 0);
        break;
    default:
        RSX_ASSERT(0, 189);
    }
}

rsx_fb::rsx_fb()
{
    m_vram_size = rsx_rd32(0x10020C) & 0xFFF00000;
    m_vram_base = rsx_get_device()->m_bus->vram_base();
    RSX_ASSERT(m_vram_size == rsx_get_device()->m_bus->vram_size(), 41);
    m_tags = rsx_rd32(0x100320) + 1;
    setup();
}
