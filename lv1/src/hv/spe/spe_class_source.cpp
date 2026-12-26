#define SPIN_LOCK_LATE_LOCK
#include "logical_spe.h"

#define REG64(base, off)    (*(volatile u64 *)((char *)(base) + (off)))

static inline volatile u64 &class_reg(spe_hw *hw, u64 reg, u64 cls)
{
    u64 off = 8 * cls;
    u64 regs = hw->m_priv1 + reg;
    return *(volatile u64 *)(off + regs);
}

static inline volatile u64 &page_reg(spe_shadow *s, u64 reg, u64 cls)
{
    u64 off = 8 * cls;
    u64 regs = s->m_page + reg;
    return *(volatile u64 *)(off + regs);
}

static inline u64 class_status(spe_class_source *c)
{
    return class_reg(c->m_shadow->m_hw, 0x140, c->m_class);
}

spe_class_source::spe_class_source(spe_shadow *s, u64 cls)
    : spe_irq_source(s, cls)
{
}

u64 spe_class_source::raised()
{
    u64 cls = m_class;
    spe_shadow *s = m_shadow;
    u64 st = class_reg(s->m_hw, 0x140, cls);
    s->update_page(cls, st);
    if ((st & m_mask) != 0 && !m_pending) {
        m_pending = true;
        return 1;
    }
    return 0;
}

u64 spe_class_source::peek()
{
    return class_status(this);
}

void spe_class_source::rearm()
{
    spin_lock::lock g(&m_lock);
    spe_hw *hw = m_shadow->m_hw;
    m_pending = false;
    if (__builtin_expect(hw != 0, 1) && (class_reg(hw, 0x140, m_class) & m_mask) != 0) {
        m_pending = true;
        fire();
    }
}

int spe_class_source::set_mask(u64 mask)
{
    spin_lock::late_lock g(&m_lock);
    m_mask = mask;
    spe_hw *hw = m_shadow->m_hw;
    if (__builtin_expect(hw != 0, 1)) {
        class_reg(hw, 0x100, m_class) = mask;
    }
    return 0;
}

void spe_class_source::clear(u64 bits)
{
    spin_lock::lock g(&m_lock);
    spe_hw *hw = m_shadow->m_hw;
    __asm__ volatile("eieio" ::: "memory");
    class_reg(hw, 0x140, m_class) = bits;
    m_shadow->update_page(m_class, class_reg(hw, 0x140, m_class));
}

u64 spe_class_source::status()
{
    spin_lock::lock g(&m_lock);
    u64 cls = m_class;
    spe_shadow *s = m_shadow;
    u64 st = class_reg(s->m_hw, 0x140, cls);
    s->update_page(cls, st);
    return st;
}

void spe_class_source::stop()
{
    spin_lock::lock g(&m_lock);
    page_reg(m_shadow, -0x3FFFFFFFFFFFFEC0UL, m_class) = 0;
}

void spe_class_source::start()
{
    spin_lock::lock g(&m_lock);
    spe_hw *hw = m_shadow->m_hw;
    hw->clear_interrupt(m_class);
    m_pending = false;
    class_reg(hw, 0x100, m_class) = m_mask;
}
