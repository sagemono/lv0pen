#include "logical_spe.h"

#define REG64(base, off)    (*(u64 *)((char *)(base) + (off)))

void spe_shadow::clear_page()
{
    REG64(m_page, 0x610) = 0;
    REG64(m_page, 0x620) = 0;
    REG64(m_page, 0x800) = 0;
    REG64(m_page, 0x810) = 0;
    REG64(m_page, 0xC00) = 0;
    REG64(m_page, 0x140) = 0;
    REG64(m_page, 0x148) = 0;
    REG64(m_page, 0x150) = 0;
}

void spe_shadow::update_page(u64 cls, u64 status)
{
    switch (cls) {
    case 0:
        if ((status & 3) != 0)
            REG64(m_page, 0xC00) = REG64(m_hw->m_priv1, 0xC00);
        break;
    case 1: {
        if ((status & 2) != 0)
            REG64(m_page, 0x610) = REG64(m_hw->m_priv1, 0x610);
        spe_hw *hw = m_hw;
        REG64(m_page, 0x800) = REG64(hw->m_priv1, 0x800);
        REG64(m_page, 0x620) = REG64(hw->m_priv1, 0x620);
        if ((status & 0xC) != 0)
            REG64(m_page, 0x810) = REG64(hw->m_priv1, 0x810);
        break;
    }
    }
    ((u64 *)m_page)[((0x140 + 8 * cls) & 0x3FFFFFFFFFFFFFFFUL) / 8] = status;
}

spe_shadow::spe_shadow(u64 page)
{
    m_page = page;
    m_sr1 = 0x33;
    m_hw = 0;
    m_class0_mask = 0;
    m_tlb_index_hint = 0;
    m_resource_id = 0;
    m_fir = 0;
    memset_stub(m_slb, 0, sizeof m_slb);
    REG64(m_page, 0x610) = 0;
    REG64(m_page, 0x620) = 0;
    REG64(m_page, 0x800) = 0;
    REG64(m_page, 0x810) = 0;
    REG64(m_page, 0xC00) = 0;
    REG64(m_page, 0x140) = 0;
    REG64(m_page, 0x148) = 0;
    REG64(m_page, 0x150) = 0;
    REG64(m_page, 0xF00) = 0;
}

void spe_shadow::restore()
{
    clear_page();
    spe_hw *hw = m_hw;
    REG64(hw->m_priv1, 0) = m_sr1;
    REG64(hw->m_priv1, 0x600) = m_class0_mask;
    REG64(hw->m_priv1, 0x808) = m_tlb_index_hint;
    REG64(hw->m_priv1, 0x820) = m_resource_id;
    REG64(hw->m_priv1, 0x710) = m_fir;
    hw->clear_slbs();
}
