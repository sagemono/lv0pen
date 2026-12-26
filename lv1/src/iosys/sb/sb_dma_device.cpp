#include "iosys_sb_epcic.h"
#include "iosys_raw.h"

sb_dma_device *g_sb_dma_devices[2];

static inline volatile u32 *scc_reg(iosys_mapped_region *w, u64 off)
{
    return (volatile u32 *)((w->m_ea + off) | 0x8000000000000000UL);
}

sb_dma_device *get_sb_dma_device(u64 index)
{
    return g_sb_dma_devices[index];
}

int sb_dma_device::clock_on()
{
    volatile u32 *ck = scc_reg(m_ctl_regs, SCC_CKCTRL);
    u32 v = *ck | SCC_CKCTRL_ATARESET | SCC_CKCTRL_OCLKEN;
    *ck = v;
    *ck = v | SCC_CKCTRL_CRST;
    for (u64 i = 0; ; ) {
        i++;
        if ((*scc_reg(m_ctl_regs, SCC_CKCTRL) & SCC_CKCTRL_CRST) == SCC_CKCTRL_CRST)
            return 0;
        iosys_udelay(1);
        if (i == 1000000)
            return 9;
    }
}

int sb_dma_device::reset()
{
    volatile u32 *ck = scc_reg(m_ctl_regs, SCC_CKCTRL);
    u32 v = *ck;
    *ck = v | SCC_CKCTRL_LCLKEN;
    u32 on = v | 5;
    *ck = on;
    iosys_udelay(10);
    *scc_reg(m_ctl_regs, SCC_CKCTRL) = on | SCC_CKCTRL_ATARESET;
    iosys_udelay(225);
    return clock_on();
}

int sb_dma_device::clock_off()
{
    volatile u32 *ck = scc_reg(m_ctl_regs, SCC_CKCTRL);
    *ck = *ck & ~SCC_CKCTRL_CRST;
    u32 v;
    for (u64 i = 0; ; ) {
        i++;
        v = *scc_reg(m_ctl_regs, SCC_CKCTRL);
        if ((v & SCC_CKCTRL_CRST) == 0)
            break;
        iosys_udelay(1);
        if (i == 1000000)
            return 9;
    }
    if (m_io->is_chip_type4() && !(m_io->m_chip_word2 & 0x800000)) {
        m_224[13] = 0;
        m_224[12] = 7048;
    }
    *scc_reg(m_ctl_regs, SCC_CKCTRL) = v & ~SCC_CKCTRL_OCLKEN;
    return 0;
}

int sb_dma_device::set_window(u32 index, u64 handle, u32 size, u64 endian)
{
    u32 mode;
    if (endian <= 1)
        mode = 0;
    else if (endian == 2)
        mode = 1;
    else if (endian == 3)
        mode = 2;
    u32 bits, mask;
    u64 off;
    if (index == 0) {
        bits = mode;
        mask = ~3U;
        off = 16;
    } else if (index == 1) {
        bits = mode << 2;
        mask = ~0xCU;
        off = 20;
    } else if (index == 2) {
        bits = mode << 4;
        mask = ~0x30U;
        off = 24;
    } else if (index == 3) {
        bits = mode << 6;
        mask = ~0xC0U;
        off = 28;
    } else if (index == 4) {
        bits = mode << 8;
        mask = ~0x300U;
        off = 32;
    } else if (index == 5) {
        bits = mode << 10;
        mask = ~0xC00U;
        off = 36;
    } else {
        bits = mode;
        mask = ~3U;
        off = 16;
    }
    volatile u32 *ec = scc_reg(m_ctl_regs, SCC_ECMODE);
    *ec = (*ec & mask) | bits;
    u32 v = 31;
    if (size != 0) {
        bool not_pow2 = (size & -size) != size;
        v = (!not_pow2 + __builtin_clz(size)) | handle;
    }
    *scc_reg(m_win_regs, off) = v;
    return 0;
}

int sb_dma_device::allocate_dma(u64 lpar, u64 size, u64 page_size, u64 flags, u64 *region,
                                u32 *where)
{
    spin_lock::guard g(&m_lock);
    *where = 0;
    int rc = m_dev->reserve_dma_checked(lpar, size, page_size, region, where);
    if (rc == 0) {
        u64 r = *region;
        u32 i;
        for (i = 0; i < 6; i++)
            if (!m_windows[i].m_used)
                break;
        u32 where2;
        if (i < 6) {
            m_windows[i].m_lpar = lpar;
            m_windows[i].m_used = true;
            m_windows[i].m_handle = r;
            rc = set_window(i, (u32)*region, size, flags);
            if (rc == 0)
                return rc;
            m_dev->release_dma_at(lpar, *region, &where2);
            return -2;
        }
        m_dev->release_dma_at(lpar, r, &where2);
        rc = -2;
    }
    return rc;
}

int sb_dma_device::free_dma(u64 lpar, u64 region, u32 *where)
{
    spin_lock::guard g(&m_lock);
    *where = 0;
    int rc = m_dev->release_dma_at(lpar, region, where);
    switch (rc) {
    case 0:
        u32 i;
        for (i = 0; i < 6; i++)
            if (m_windows[i].m_used && m_windows[i].m_lpar == lpar
                && (u32)region == m_windows[i].m_handle)
                break;
        if (i < 6) {
            set_window(i, 0, 0, 0);
            for (i = 0; i < 6; i++)
                if (m_windows[i].m_used && m_windows[i].m_lpar == lpar
                        && m_windows[i].m_handle == (u32)region)
                        break;
            if (i < 6) {
                m_windows[i].m_used = false;
                set_window(i, 0, 0, 0);
                return rc;
            }
        }
        return -1;
    }
    return rc;
}

int sb_dma_device::close(u64 lpar)
{
    spin_lock::guard g(&m_lock);
    if (m_state != 0) {
        if (m_dev->m_owner == lpar) {
            for (u32 i = 0; i < 6; i++) {
                if (m_windows[i].m_used) {
                    m_windows[i].m_used = false;
                    set_window(i, 0, 0, 0);
                }
            }
            *scc_reg(m_ctl_regs, SCC_ECMODE) = 0;
        }
        m_state = 3;
    }
    return m_dev->close(lpar);
}

void sb_dma_device::close_all(u64 lpar)
{
    g_sb_dma_devices[0]->close(lpar);
    g_sb_dma_devices[1]->close(lpar);
}

void sb_dma_device::stop_clocks()
{
    volatile u32 *a = scc_reg(g_sb_dma_devices[0]->m_ctl_regs, SCC_CKCTRL);
    volatile u32 *b = scc_reg(g_sb_dma_devices[1]->m_ctl_regs, SCC_CKCTRL);
    *a &= ~SCC_CKCTRL_OCLKEN;
    *b &= ~SCC_CKCTRL_OCLKEN;
}

int sb_dma_device::create()
{
    int rc = -2;
    sb_dma_device *d0 = new (std::nothrow) sb_dma_device(get_ioif(), 3);
    if (d0 != 0) {
        d0->setup();
        sb_dma_device *d1 = new (std::nothrow) sb_dma_device(get_ioif(), 4);
        if (d1 != 0) {
            d1->setup();
            d0->pair(d1);
            d0->start();
            g_sb_dma_devices[0] = d0;
            rc = d1->start();
            g_sb_dma_devices[1] = d1;
        }
    }
    return rc;
}

int sb_dma_device::open(u64 lpar)
{
    spin_lock::guard g(&m_lock);
    int rc = m_dev->open(lpar);
    if (rc == 0) {
        switch ((unsigned char)m_dev->is_owner(lpar)) {
        case 0:
            rc = -5;
            break;
        default:
            if (m_state == 3) {
                if ((*m_216 & 0x20000000) == 0) {
                    clock_off();
                    clock_on();
                } else {
                    *scc_reg(m_ctl_regs, SCC_CKCTRL) = 0;
                    clock_off();
                    *scc_reg(m_ctl_regs, SCC_MAEC);
                    reset();
                }
            }
            m_state = 2;
        }
    }
    return rc;
}
