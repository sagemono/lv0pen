#include "logical_spe.h"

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

extern const u64 g_spe_restore_offsets[];
extern const u64 g_spe_restore_values[];
extern const u64 g_spe_restore_cntl[];

extern const u8 g_spe_size_codes[4] = { 24, 20, 16, 0 };

void spe_hw::clear_interrupt(u64 cls)
{
    class_reg(this, 0x100, cls) = 0;
    class_reg(this, 0x140, cls) = class_reg(this, 0x140, cls);
}

__attribute__((used)) inline void spe_delay()
{
    for (int i = 10; i != 0; i--)
        __asm__ volatile("nop");
}

void spe_hw::load_registers(u64 from, u64 to)
{
    for (u64 i = from; i <= to; i++) {
        REG64(m_ps, 0x64060) = g_spe_restore_cntl[i];
        eieio();
        REG64(m_ps, g_spe_restore_offsets[i]) = g_spe_restore_values[i];
        eieio();
    }
}

void spe_hw::invalidate_tlb()
{
    for (u64 i = 0; i < 64; i++)
        REG64(m_priv1, 0x540) = (i << 2) | 0xC000000000000000UL;
    eieio();
}

void spe_hw::clear_slbs()
{
    REG64(m_ps, 0x61128) = 0;
    eieio();
    for (u64 i = 0; i < 8; i++) {
        REG64(m_ps, 0x61108) = i;
        eieio();
        REG64(m_ps, 0x61118) = 0;
        eieio();
        REG64(m_ps, 0x61110) = 0;
        eieio();
    }
}

void spe_hw::clear_interrupt_status()
{
    REG64(m_priv1, 0x140) = ~0UL;
    REG64(m_priv1, 0x148) = ~0UL;
    REG64(m_priv1, 0x150) = ~0UL;
}

void spe_hw::mask_interrupts()
{
    REG64(m_priv1, 0x100) = 0;
    REG64(m_priv1, 0x108) = 0;
    REG64(m_priv1, 0x110) = 0;
}

static inline u64 mfc_bits(spe_hw *hw, u64 mask)
{
    return mask & REG64(hw->m_ps, 0x63000);
}

void spe_hw::wait_all(u64 mask)
{
    for (;;) {
        if (__builtin_expect(mfc_bits(this, mask) == mask, 1))
            return;
        spe_delay();
    }
}

void spe_hw::wait_any(u64 mask)
{
    for (;;) {
        if (__builtin_expect(mfc_bits(this, mask) != 0, 1))
            return;
        spe_delay();
    }
}

void spe_hw::wait_clear(u64 mask)
{
    for (;;) {
        if (__builtin_expect(mfc_bits(this, mask) == 0, 1))
            return;
        spe_delay();
    }
}

u32 spe_hw::stopped()
{
    eieio();
    return (REG32(m_ps, 0x44014) >> 16) & 1;
}

static inline u64 size_code(u64 size)
{
    const u8 *p;
    for (p = g_spe_size_codes; p != g_spe_size_codes + 3; p++)
        if (*p == size)
            break;
    return p - g_spe_size_codes;
}

void spe_hw::set_allocation(u64 sizes)
{
    u64 a = size_code(sizes >> 56);
    u64 b = size_code((sizes >> 48) & 0xff);
    u64 v = REG64(m_priv1, 0x580);
    REG64(m_priv1, 0x580) = (v & 0x0FFFFFFFFFFFFFFFUL) | a << 62 | b << 60;
}

void spe_hw::clear_allocation_enable()
{
    REG64(m_priv1, 0x580) &= ~(1UL << 54);
}

void spe_hw::release_context()
{
    m_context->release();
    m_context = 0;
}

void spe_hw::set_context(auto_release_object *c)
{
    c->add_ref();
    m_context = c;
}
