#define POST_SB_INIT
#include "iosys_ioif.h"
#include "iosys_sb_epcic.h"
#include "iosys_device.h"
#include "cellos_std.h"
#include "console.h"
#include "loader_param.h"

static inline volatile u32 *sb_mmio(u64 ea, u64 off)
{
    return (volatile u32 *)((ea + off) | 0x8000000000000000UL);
}
static inline u32 sb_read(u64 ea, u64 off)
{
    return *sb_mmio(ea, off);
}
static inline void sb_write(u64 ea, u64 off, u32 v)
{
    *sb_mmio(ea, off) = v;
}

int sb_bridge::reset_window()
{
    m_block_region = m_forward1;
    return 0;
}

int sb_bridge::create_dma_page()
{
    m_dma_page = 0;
    sb_dma_page *page = new (std::nothrow) sb_dma_page(m_regs);
    m_dma_page = (sb_component *)page;
    if (page == 0)
        return -1;
    return page->allocate();
}

#define SB_WINDOW_BASE          0x1C000000UL

int sb_bridge::create_reg_blocks()
{
    u64 ea = m_regs->m_ea;
    u32 base = sb_read(ea, 0xF9000);
    u32 mask = sb_read(ea, 0xF9004);
    m_blocks[0] = 0;
    u64 addr = (u64)base * 16;
    if (addr >= SB_WINDOW_BASE)
        m_blocks[0] = new (std::nothrow) sb_reg_block(0, base, mask, addr - SB_WINDOW_BASE, m_block_region, m_regs);

    if (addr != SB_WINDOW_BASE) {
        mask = sb_read(m_regs->m_ea, 0xF900C);
        if (mask & 8) {
            m_blocks[1] = 0;
            base = sb_read(m_regs->m_ea, 0xF9008);
            addr = (u64)base * 16 & 0xFFFFFFFF0UL;
            if (addr < SB_WINDOW_BASE)
                goto window2;
        } else {
            mask = 0x202048;
            base = 0x1C00000;
            addr = 0x1C000000;
            m_blocks[1] = 0;
        }
        m_blocks[1] = new (std::nothrow) sb_reg_block(1, base, mask, addr - SB_WINDOW_BASE, m_block_region, m_regs);
    }
window2:
    mask = sb_read(m_regs->m_ea, 0xF9014);
    if (mask & 8) {
        m_blocks[2] = 0;
        base = sb_read(m_regs->m_ea, 0xF9010);
        addr = (u64)base * 16 & 0xFFFFFFFF0UL;
        if (addr < SB_WINDOW_BASE)
            goto window3;
    } else {
        mask = 0x205008;
        base = 0x1D00000;
        addr = 0x1D000000;
        m_blocks[2] = 0;
    }
    m_blocks[2] = new (std::nothrow) sb_reg_block(2, base, mask, addr - SB_WINDOW_BASE, m_block_region, m_regs);
window3:
    m_blocks[3] = 0;
    m_blocks[3] = new (std::nothrow) sb_reg_block(3, 0x1D10000, 0x205008, 0x1100000, m_block_region, m_regs);
    m_blocks[6] = 0;
    m_blocks[6] = new (std::nothrow) sb_reg_block(6, 0x100000, 0x30300A, 0, m_forward3, m_regs);
    m_blocks[6]->write8(56, 0xFF);
    m_blocks[6]->write8(40, 0);

    mask = sb_read(m_regs->m_ea, 0xF903C);
    if (mask & 8) {
        m_blocks[7] = 0;
        base = sb_read(m_regs->m_ea, 0xF9038);
        addr = (u64)base * 16 & 0xFFFFFFFF0UL;
        if (addr < SB_WINDOW_BASE)
            return 0;
        mask = (mask & ~0xF00) | 0x600;
    } else {
        m_blocks[7] = 0;
        mask = 0x23F638;
        base = 0x20000000;
        addr = 0x200000000UL;
    }
    m_blocks[7] = new (std::nothrow) sb_reg_block(7, base, mask, addr - SB_WINDOW_BASE, m_block_region, m_regs);
    return 0;
}

int sb_bridge::map_regions()
{
    int rc = -1;
    if ((ioif *)m_id == 0)
        return rc;
    m_device = (iosys_mapped_region *)((ioif *)m_id)->device(10);
    if (m_device == 0)
        return rc;
    rc = -2;
    if (((ioif_device *)m_device)->map_mmio_slot_locked(0, &m_ctl, 0) != 0)
        return rc;
    if (((ioif_device *)m_device)->map_mmio_slot_locked(1, &m_forward1, 0) != 0)
        return rc;
    if (((ioif_device *)m_device)->map_mmio_slot_locked(2, &m_regs, 0) != 0)
        return rc;
    rc = ((ioif_device *)m_device)->map_mmio_slot_locked(3, &m_forward3, 0);
    if (rc != 0) {
        console_puts("can't get GBUSC forward region 3\n");
        return -2;
    }

    u64 ea = m_ctl->m_ea;
    sb_write(ea, 880, ((ioif *)m_id)->size_code(0x04000000) | 0x1C000402);
    sb_write(ea, 872, ((ioif *)m_id)->size_code(0x00100000) | 0x00F00402);
    sb_write(ea, 864, ((ioif *)m_id)->size_code(0x01000000) | 0x01000402);
    sb_write(ea, 96, 0x0FC00000);
    sb_write(ea, 100, 0x01C00000);
    sb_write(ea, 104, 0x0FFF0000);
    sb_write(ea, 108, 0xFFF10000);
    sb_read(ea, 112);
    sb_read(ea, 116);
    u32 window = sb_read(ea, 48);
    if ((window & 0xFFFF) == 0x5000) {
        m_dma_offset &= (u64)(window & 0xFFFF0000) << 4;
    } else {
        sb_write(ea, 56, 0x08005000);
        sb_write(ea, 60, 0x80000001);
    }
    for (int i = 0; i < 12; i++)
        sb_read(ea, 48 + i * 4);
    sb_write(ea, 4, 0x80000001);
    sb_read(ea, 0);
    sb_read(ea, 4);
    sb_read(ea, 8);
    sb_read(ea, 12);
    sb_read(ea, 16);
    sb_read(ea, 20);
    return rc;
}

int sb_bridge::unmask_errors()
{
    u64 ea = m_regs->m_ea;
    *sb_mmio(ea, 0xFF508) &= ~0x20;
    *sb_mmio(ea, 0xFF50C) &= ~0x20;
    *sb_mmio(ea, 0xFF528) &= ~0x20;
    *sb_mmio(ea, 0xFF52C) &= ~0x20;
    *sb_mmio(ea, 0xFF530) = (*sb_mmio(ea, 0xFF530) & ~0x20) | 0x20;
    return 0;
}

int sb_bridge::initialize()
{
    int rc = map_regions();
    if (rc < 0)
        return rc;
    m_block_region = m_forward1;
    rc = create_reg_blocks();
    if (rc < 0)
        return rc;

    m_dma_page = 0;
    sb_dma_page *page = new (std::nothrow) sb_dma_page(m_regs);
    m_dma_page = (sb_component *)page;
    if (page == 0)
        return -1;
    rc = page->allocate();
    if (rc < 0)
        return rc;

    u64 ea = m_regs->m_ea;
    *sb_mmio(ea, 0xFF508) &= ~0x20;
    *sb_mmio(ea, 0xFF50C) &= ~0x20;
    *sb_mmio(ea, 0xFF528) &= ~0x20;
    *sb_mmio(ea, 0xFF52C) &= ~0x20;
    *sb_mmio(ea, 0xFF530) = (*sb_mmio(ea, 0xFF530) & ~0x20) | 0x20;

    u64 config;
    loader_param_table *t = loader_params();
    if (t != 0 && (unsigned char)loader_param_get(t, "sys.hw.config", &config) && (long)config >= 0) {
        u64 r = m_regs->m_ea;
        *sb_mmio(r, 0xFF508) &= ~0x10;
        *sb_mmio(r, 0xFF50C) &= ~0x10;
        *sb_mmio(r, 0xFF528) &= ~0x10;
        *sb_mmio(r, 0xFF52C) &= ~0x10;
        *sb_mmio(r, 0xFF530) = (*sb_mmio(r, 0xFF530) & ~0x10) | 0x10;
    }

    u64 sb = ((ioif *)m_id)->m_sb_base;
    volatile u32 *forward = sb_mmio(sb, 0x8340);
    *forward = (*forward & ~0x30000000) | 0x10000000;
    sb_read(sb, 0x8340);
    return 0;
}

int sb_core::setup_blocks()
{
    iosys_mapped_region *regs = m_regs;
    u64 ea = regs->m_ea;

    m_blocks[0] = 0;
    sb_read(ea, 32);
    sb_write(ea, 32, 0x1F000008);
    if ((sb_read(ea, 40) & 1) != 0)
        m_blocks[0] = new (std::nothrow) sb_reg_block(0, 0, 0, 0x03000000, m_forward, 0);

    sb_write(ea, 64, 0x1E000008);
    sb_write(ea, 72, 261);
    sb_write(ea, 76, 0);
    m_blocks[1] = new (std::nothrow) sb_reg_block(1, 0, 0, 0x02000000, m_forward, 0);

    sb_write(ea, 96, 0x1C000007);
    sb_write(ea, 104, 263 + (((ioif *)m_id)->is_chip_type4() ? 0 : 0x100));
    sb_write(ea, 108, 0);
    m_blocks[2] = new (std::nothrow) sb_reg_block(2, 0, 0, 0, m_forward, 0);
    return 0;
}

int sb_core::map_regions()
{
    int rc = -1;
    if (m_id == 0)
        return rc;
    m_device = (iosys_mapped_region *)((ioif *)m_id)->device(12);
    if (m_device == 0)
        return rc;
    rc = -2;
    if (((ioif_device *)m_device)->map_mmio_slot_locked(0, &m_ctl, 0) != 0)
        return rc;
    if (((ioif_device *)m_device)->map_mmio_slot_locked(1, &m_regs, 0) != 0)
        return rc;
    rc = ((ioif_device *)m_device)->map_mmio_slot_locked(2, &m_forward, 0);
    if (rc != 0)
        return -2;

    u32 v = ((ioif *)m_id)->size_code(0x04000000) | 0x1C000402;
    sb_write(m_ctl->m_ea, 880, v);
    v = ((ioif *)m_id)->size_code(0x00001000) | 0x00FFF401;
    sb_write(m_ctl->m_ea, 872, v);
    return rc;
}

int sb_core::unmask_errors()
{
    u64 ea = m_regs->m_ea;
    *sb_mmio(ea, 1288) &= ~0x20;
    *sb_mmio(ea, 1328) = (*sb_mmio(ea, 1328) & ~0x20) | 0x20;
    return 0;
}

int sb_core::initialize()
{
    int rc = map_regions();
    if (rc < 0)
        return rc;
    rc = setup_blocks();
    if (rc < 0)
        return rc;

    u64 config;
    loader_param_table *t = loader_params();
    if (t != 0 && (unsigned char)loader_param_get(t, "sys.hw.config", &config) && (long)config >= 0) {
        u64 ea = m_regs->m_ea;
        *sb_mmio(ea, 1288) &= ~0x10;
        *sb_mmio(ea, 1292) &= ~0x10;
        *sb_mmio(ea, 1320) &= ~0x10;
        *sb_mmio(ea, 1324) &= ~0x10;
        *sb_mmio(ea, 1328) = (*sb_mmio(ea, 1328) & ~0x10) | 0x10;
    }

    ioif_device *dev = get_ioif()->device(9);
    u64 ea = 0;
    return dev->map_reserved(4096, &ea, &m_window, 12, 0xE000000000000000UL);
}
