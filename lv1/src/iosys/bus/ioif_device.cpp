#include "iosys_ioif.h"
#include "io_space.h"
#include "io_irq.h"
#include "console.h"
#include "cellos_std.h"

enum {
    IOIFC_ENABLE = 1u << 25,
    IOIFC_STATE = 3u << 23,
    IOIFC_BUSY = 3u << 23,
    IOIFC_ERROR = 1u << 5,
};

static inline u32 reg_update(u32 v, u32 mask, u32 bits)
{
    v &= ~mask;
    v |= bits;
    return v;
}

static inline volatile void *sb_real(u64 addr)
{
    return (volatile void *)(addr | 0x8000000000000000UL);
}

static inline volatile u32 *ioifc_reg(u64 off, u64 sb)
{
    return (volatile u32 *)sb_real(off + sb);
}

void ioif_device::region_base(int index, u64 *out)
{
    *out = m_mmio[index]->m_base;
}

void ioif_device::region_size(int index, u64 *out)
{
    *out = m_mmio[index]->m_size;
}

void ioif_device::window_size(u64 *out)
{
    *out = 0x80000000UL;
}

void ioif_device::dma_window_size(u64 *out)
{
    *out = 0x80000000UL;
}

int ioif_device::get_ioid(u64 *out)
{
    u64 id = m_io_space;
    int rc = -6;
    if (id != ~0UL) {
        rc = 0;
        *out = id;
    }
    return rc;
}

int ioif_device::free_irq(ioif_irq *irq, u64 n)
{
    if (irq != 0)
        delete irq;
    return 0;
}

int ioif_device::bus_address(u64 io, u64 *out)
{
    int rc = -17;
    if (m_kind == 16)
        return rc;
    u64 base = m_window_offset + m_window;
    u64 off = io - base;
    u64 bus = (off & 0x7FFFFFFF) + 0x80000000UL;
    if (base > io)
        return rc;
    *out = bus;
    if (bus <= 0x7FFFFFFF || (off & ~0x7FFFFFFFUL) != 0 || bus > 0xFFFFFFFFUL)
        return rc;
    return 0;
}

int ioif_device::translate(u64 bus, u64 *out)
{
    int rc = -17;
    if (m_kind != 16 && bus > 0x7FFFFFFF && ((bus - 0x80000000UL) & ~0x7FFFFFFFUL) == 0
        && bus <= 0xFFFFFFFFUL) {
        rc = 0;
        *out = (bus & 0x7FFFFFFF) + (m_window + m_window_offset);
    }
    return rc;
}

u32 ioif_device::address_bits(u64 size)
{
    if (size != 0) {
        int z = cntlzd(size);
        if (z > 31)
            return z - 31;
    }
    return 31;
}

void ioif_device::recover_master_error()
{
    console_puts("recover_ip_core_master_error. controller_id:");
    g_console.set_base(10);
    put_long(m_slot);
    console_puts("\n");
    if (m_ctl == 0xFFFFFFFFUL)
        return;
    u64 eo = m_ctl + 408;
    u64 co = m_ctl + 400;
    u64 sb = m_ioif->m_sb_base;
    volatile u32 *err = ioifc_reg(eo, sb);
    volatile u32 *ctl = ioifc_reg(co, sb);
    *err = reg_update(*err, IOIFC_ERROR, IOIFC_ERROR);
    *err = reg_update(*err, IOIFC_ERROR, 0);
    *ctl = reg_update(*ctl, IOIFC_ENABLE, 0);
}

int ioif_device::request_irq(long (*fn)(void *), void *arg, u64 irq_no, ioif_irq **out)
{
    ioif_irq *irq = new (std::nothrow) ioif_irq(fn, arg, irq_no);
    m_irq = irq;
    if (irq == 0)
        return -2;
    *out = irq;
    irq->m_table->route(irq->m_irq, 0);
    return 0;
}

int ioif_device::release_io(u64 base)
{
    return m_ioif->release_handle(m_slot, base);
}

int ioif_device::unmap_io(u64 bus, u64 size, u64 shift, u64 ea, bool flag)
{
    return m_ioif->unmap_dma(m_slot, bus, size, shift, ea, m_io_space, flag);
}

int ioif_device::map_io(u64 bus, u64 size, u64 shift, u64 flags, u64 *ea)
{
    return m_ioif->map_dma(m_slot, bus, size, shift, flags, ea, m_io_space);
}

int ioif_device::allocate_io(u64 size, u64 *base, u64 shift, u64 lpar)
{
    if (m_io_space == ~0UL)
        return -17;
    return m_ioif->map_io(m_slot, size, base, shift);
}

int ioif_device::io_of(u64 bus, u64 *io)
{
    return m_ioif->real_address(m_slot, bus, io);
}

int ioif_device::unmap_mmio(u64 addr)
{
    return m_ioif->check_address(addr);
}

int ioif_device::unmap_mmio_region(u64 addr, u64 ea)
{
    return m_ioif->v_22BD9C();
}

int ioif_device::map_mmio_region(u64 addr, u64 size, u64 flags, u64 *ea)
{
    return m_ioif->map_mmio(m_slot, addr, size, flags, ea);
}

int ioif_device::map_mmio(u64 addr, u64 size)
{
    return m_ioif->check_range(addr, size);
}

void ioif_device::add_region(u64 index, u64 addr, u64 size)
{
    add_mmio(index, addr, size);
    if (index == 0)
        m_ctl = addr;
}

ioif_device::~ioif_device()
{
}

int ioif_device::clear_error()
{
    if (m_ctl == 0xFFFFFFFFUL)
        return -11;
    u64 co = m_ctl + 400;
    if ((*ioifc_reg(co, m_ioif->m_sb_base) & IOIFC_STATE) != 0)
        recover_master_error();
    u64 eo = m_ctl + 408;
    co = m_ctl + 400;
    u64 sb = m_ioif->m_sb_base;
    volatile u32 *err = ioifc_reg(eo, sb);
    volatile u32 *ctl = ioifc_reg(co, sb);
    *err = reg_update(*err, IOIFC_ERROR, 0);
    *ctl = reg_update(*ctl, IOIFC_ENABLE, 0);
    return 0;
}

int ioif_device::set_window(u64 io)
{
    u64 reg = 0x80200 + (u64)m_kind * 4;
    u64 high = 0;
    if (m_kind == 16)
        return -17;
    u32 v = *(volatile u32 *)sb_real(reg + m_ioif->m_sb_base);
    u32 trxba = *(volatile u32 *)sb_real(m_ioif->m_sb_base + 0x80240);
    if (__builtin_expect(trxba != 0, 0)) {
        console_puts("bus: warning ! IOIFC trxba is not zero : 0x");
        g_console.set_base(16);
        put_long(trxba);
        console_puts("\n");
        high = (u64)trxba << 32;
        if (high > io)
            return -17;
    }
    u64 window = (io - high) & ~0x7FFFFFFFUL;
    m_window_offset = high;
    *(volatile u32 *)sb_real(reg + m_ioif->m_sb_base) = (v & 0xFFFFFF00) + ((window >> 28) & 0xF8);
    m_window = window;
    return 0;
}

int ioif_device::enable(bool on)
{
    if (m_ctl == 0xFFFFFFFFUL)
        return -11;
    if (m_slot > 5)
        return 0;
    u64 co = m_ctl + 400;
    u64 sb = m_ioif->m_sb_base;
    volatile u32 *ctl = ioifc_reg(co, sb);
    *ctl = reg_update(*ctl, IOIFC_ENABLE, IOIFC_ENABLE);
    if (on)
        return 0;
    for (int n = 21; (*ctl & IOIFC_STATE) == IOIFC_BUSY && n != 0; n--)
        ;
    u64 eo = m_ctl + 408;
    volatile u32 *err = ioifc_reg(sb, eo);
    *err = reg_update(*err, IOIFC_ERROR, IOIFC_ERROR);
    return 0;
}

ioif_device::ioif_device(u32 slot, u64 unused, u32 kind, ioif *io)
    : iosys_device(0), m_slot(slot), m_ioif(io), m_irq(0), m_ctl(0xFFFFFFFFUL), m_kind(kind),
      m_window(0), m_window_offset(0)
{
    if (kind == 16)
        return;
    if (slot == 6)
        m_io_space = 0;
    else
        allocate_bus_ioid(0, &m_io_space);
    volatile u32 *r = (volatile u32 *)sb_real((u64)m_kind * 4 + (m_ioif->m_sb_base + 0x80200));
    *r = ((u16)m_io_space << 16) + (*r & 0xFFFF);
}
