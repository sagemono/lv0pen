#define SPIN_LOCK_PLAIN_DTOR
#define SPIN_LOCK_LATE_LOCK

#include "isolated_spe.h"

void spe_delay();

#define REG64(base, off)    (*(volatile u64 *)((char *)(base) + (off)))
#define REG32(base, off)    (*(volatile u32 *)((char *)(base) + (off)))

static inline volatile u64 &class_reg(spe_hw *hw, u64 reg, u64 cls)
{
    u64 off = 8 * cls;
    u64 regs = hw->m_priv1 + reg;
    return *(volatile u64 *)(off + regs);
}

static inline void eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}

u64 iso_class_source::peek()
{
    return m_status;
}

u64 iso_class_source::status()
{
    spin_lock::lock g(&m_lock);
    u64 status = m_status;
    __asm__("" : "+m"(g));
    return status;
}

iso_class_source::iso_class_source(spe_shadow *s, int cls, int direct, iso_clear_fn fn,
                                   void *arg)
    : spe_irq_source(s, cls)
{
    m_direct = direct;
    m_status = 0;
    m_on_clear = fn;
    m_arg = arg;
}

u64 iso_class_source::raised()
{
    u64 ret = 0;
    spe_hw *hw = m_shadow->m_hw;
    u64 st = class_reg(hw, 0x140, m_class);
    if (st == 0)
        return ret;
    u64 old = m_status;
    u64 a = 0, b = 0, clear = 0;
    if (m_class == 1) {
        b = 0;
        clear = 0;
        a = 0;
    } else if (m_class == 2) {
        spu_handle_class2_interrupt(spu_id_of(hw), st, &clear, &a, &b);
    } else {
        spu_handle_class0_interrupt(spu_id_of(hw), st, &clear, &a, &b);
    }
    u64 bits = st & ~clear;
    ret = 0;
    if (m_class == 0) {
        bits = 0;
        if ((a & 0xF000) == 0x1000)
            bits = 0x100000008UL;
        if ((a & 0xF00) == 0x100)
            bits |= 4;
        if ((a & 0xF0) == 0x10)
            bits |= 2;
        if ((a & 0xF) == 1)
            bits |= 1;
        if ((b & 0xF000) == 0x1000)
            bits |= 0x100000008UL;
        if ((b & 0xF00) == 0x100)
            bits |= 4;
        if ((b & 0xF0) == 0x10)
            bits |= 2;
        if ((b & 0xF) == 1)
            bits |= 1;
    } else if (m_class == 2) {
        bits = 0;
        u64 halt = a & 0xF0;
        if (halt == 0x30 || halt == 0x50) {
            bits = 2;
            if (m_direct != 0) {
                bits = 0;
                REG64(hw->m_priv1, 0x150) = 2;
            }
            shadow()->stopped(4);
            ret = halt == 0x50 ? 0x20000 : 0x60000;
        }
        if ((a & 0xF) == 1)
            bits |= 1;
        else if ((a & 0xF) == 2)
            ret |= 0x10000;
        if ((b & 0xF0000) == 0x10000)
            bits |= 0x10;
        if ((b & 0xF000) == 0x1000)
            bits |= 8;
        if ((b & 0xF00) == 0x100)
            bits |= 4;
        if ((b & 0xF0) == 0x30) {
            if (m_direct != 0)
                REG64(hw->m_priv1, 0x150) = 2;
            else
                bits |= 2;
            ret |= 0x60000;
            shadow()->stopped(8);
        }
        if ((b & 0xF) == 1)
            bits |= 1;
    }
    m_status |= bits;
    m_shadow->update_page(m_class, m_status);
    if ((m_mask & ~old & bits) != 0 && !m_pending) {
        ret |= 1;
        m_pending = true;
    }
    return ret;
}

static inline volatile u64 &page_class_word(u64 page, u64 cls)
{
    u64 off = 8 * cls;
    u64 words = page + 0xC000000000000140UL;
    return *(volatile u64 *)(off + words);
}

void iso_class_source::stop()
{
    spin_lock::late_lock g(&m_lock);
    m_status = 0;
    page_class_word(m_shadow->m_page, m_class) = 0;
}

void iso_class_source::start()
{
    spin_lock::lock g(&m_lock);
    spe_hw *hw = m_shadow->m_hw;
    m_mask = g_spe_class_masks[m_class];
    hw->clear_interrupt(m_class);
    m_pending = false;
    class_reg(hw, 0x100, m_class) = m_mask;
}

void iso_class_source::rearm()
{
    spin_lock::late_lock g(&m_lock);
    m_pending = false;
    if ((m_status & m_mask) != 0) {
        m_pending = true;
        (void)REG64(m_shadow->m_page, 0x620);
        fire();
    }
}

int iso_class_source::set_mask(u64 mask)
{
    spin_lock::lock g(&m_lock);
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(hw == 0, 0)) {
        m_mask = mask;
        return false;
    }
    bool stopped;
    spu_is_stopped(spu_id_of(hw), &stopped);
    if (__builtin_expect(!stopped, 0))
        return true;
    m_mask = mask;
    class_reg(hw, 0x100, m_class) = mask;
    return false;
}

void iso_class_source::clear(u64 bits)
{
    spin_lock::lock g(&m_lock);
    spe_hw *hw = m_shadow->m_hw;
    eieio();
    class_reg(hw, 0x140, m_class) = bits & m_status;
    m_status &= ~bits;
    m_shadow->update_page(m_class, m_status);
    if (m_on_clear != 0)
        m_on_clear(bits, m_arg);
}

void spe_exit_isolation(spe_hw *hw)
{
    hw->mask_interrupts();
    spu_exit_isolation(spu_id_of(hw));
    __asm__ volatile("mr 1,1");
    while ((REG32(hw->m_ps, 0x44024) & 1) != 0)
        spe_delay();
    __asm__ volatile("mr 2,2");
    u64 a = 0, b = 0, clear = 0;
    spu_handle_class2_interrupt(spu_id_of(hw), 2, &a, &b, &clear);
    hw->clear_interrupt_status();
}

iso_shadow::iso_shadow(u64 page)
    : spe_shadow(page)
{
}

void iso_shadow::set_error(int rc)
{
    REG64(m_page, 0xF10) |= 1;
    REG32(m_page, 0xF18) = rc;
}

void iso_shadow::restore()
{
    clear_page();
    spe_hw *hw = m_hw;
    REG64(hw->m_priv1, 0) = m_sr1;
    REG64(hw->m_priv1, 0x600) = m_class0_mask;
    REG64(hw->m_priv1, 0x808) = m_tlb_index_hint;
    REG64(hw->m_priv1, 0x820) = m_resource_id;
    REG64(hw->m_priv1, 0x710) = m_fir;
    REG64(m_page, 0xF10) = 0;
    REG32(m_page, 0xF18) = 0;
    REG32(m_page, 0x30) = 0;
    hw->clear_slbs();
    for (u64 i = 0; i < 8; i++) {
        spe_hw *h = m_hw;
        REG64(h->m_ps, 0x61108) = i;
        eieio();
        REG64(h->m_ps, 0x61118) = m_slb[i].vsid;
        eieio();
        REG64(h->m_ps, 0x61110) = m_slb[i].esid;
        eieio();
    }
}

void iso_shadow::stopped(int how)
{
    REG32(m_page, 0x30) = REG32(m_hw->m_ps, 0x44024);
    REG64(m_page, 0xF10) = how | REG64(m_page, 0xF10);
}
