#include "iosys_sb_epcic.h"
#include "console.h"
#include "loader_param.h"
#include "cellos_std.h"

enum {
    EPCI_CNF04 = 0x004, EPCI_CNF10 = 0x010, EPCI_CNF14 = 0x014, EPCI_CNF18 = 0x018,
    EPCI_CNF3C = 0x03C, EPCI_CNF40 = 0x040,
    EPCI_PVBAT = 0x100, EPCI_VPMBAT = 0x104, EPCI_VCSR = 0x110, EPCI_VIENAB = 0x114,
    EPCI_VISTAT = 0x118, EPCI_VRDCOUNT = 0x124, EPCI_BAM0 = 0x12C, EPCI_BAM1 = 0x134,
    EPCI_BAM2 = 0x13C,
    EPCI_CLKRST = 0x800,
    EPCI_INTSET = 0x804, EPCI_STATUS = 0x808, EPCI_ABTSET = 0x80C, EPCI_CNTOPT = 0x81C,
    EPCI_ECMODE = 0xF00,
    EPCI_CKCTRL = 0xFF0
};

static inline volatile u32 *reg32(u64 addr)
{
    return (volatile u32 *)(addr | 0x8000000000000000UL);
}

static inline void eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}

void sb_reg_block::write8(u64 off, u8 v)
{
    *(volatile u8 *)((off + m_offset + m_region->m_ea) | 0x8000000000000000UL) = v;
}

int sb_reg_block::read16(u64 off)
{
    return *(volatile u16 *)((off + m_offset + m_region->m_ea) | 0x8000000000000000UL);
}

void sb_reg_block::write16(u64 off, u16 v)
{
    *(volatile u16 *)((off + m_offset + m_region->m_ea) | 0x8000000000000000UL) = v;
}

u32 sb_reg_block::read32(u64 off)
{
    return *reg32(off + m_offset + m_region->m_ea);
}

u64 sb_reg_block::address()
{
    return m_region->m_ea + m_offset;
}

u64 sb_reg_block::io_address()
{
    return m_region->m_region->m_base + m_region->m_offset + m_offset;
}

sb_reg_block::~sb_reg_block()
{
}

void sb_reg_block::write32(u64 off, u32 v)
{
    *reg32(off + m_offset + m_region->m_ea) = v;
}

sb_reg_block::sb_reg_block(u32 index, u32 base_reg, u32 mask_reg, u64 offset,
                           iosys_mapped_region *region, iosys_mapped_region *cfg)
    : m_index(index), m_base_reg(base_reg), m_mask_reg(mask_reg), m_offset(offset),
      m_region(region)
{
    if (cfg == 0)
        return;
    u64 breg = (u64)index * 8 + 0xF9000;
    u64 mreg = (u64)index * 8 + 0xF9004;
    volatile u32 *b = reg32(breg + cfg->m_ea);
    volatile u32 *m = reg32(cfg->m_ea + mreg);
    *b = base_reg;
    (void)*b;
    *m = mask_reg;
    (void)*m;
}

sb_bridge::sb_bridge(u64 id)
    : m_id(id), m_device(0), m_dma_page(0), m_ctl(0), m_forward1(0), m_regs(0), m_forward3(0), m_block_region(0),
      m_dma_offset(0x80000000UL), m_probed(false), m_present(false)
{
    for (int i = 0; i < 8; i++)
        m_blocks[i] = 0;
}

void sb_bridge::write_window_mask(u32 v)
{
    *reg32(m_regs->m_ea + 0xF9004) = v;
}

sb_bridge::~sb_bridge()
{
    if (m_dma_page != 0)
        delete m_dma_page;
    for (int i = 0; i < 8; i++)
        if (m_blocks[i] != 0)
            delete m_blocks[i];
}

void sb_bridge::disable_irq(u32 n)
{
    u32 mask = ~(1 << n);
    if (n > 7)
        return;
    *reg32(m_regs->m_ea + 0xFF508) &= mask;
    *reg32(m_regs->m_ea + 0xFF50C) &= mask;
    *reg32(m_regs->m_ea + 0xFF528) &= mask;
    *reg32(m_regs->m_ea + 0xFF52C) &= mask;
    *reg32(m_regs->m_ea + 0xFF530) &= mask;
}

void sb_bridge::route_irq(u32 n)
{
    u32 bit = 1 << n;
    u32 mask = ~bit;
    if (n > 7)
        return;
    *reg32(m_regs->m_ea + 0xFF508) &= mask;
    *reg32(m_regs->m_ea + 0xFF50C) &= mask;
    *reg32(m_regs->m_ea + 0xFF528) &= mask;
    *reg32(m_regs->m_ea + 0xFF52C) &= mask;
    volatile u32 *r = reg32(m_regs->m_ea + 0xFF530);
    *r = (*r & mask) | bit;
}

sb_core::sb_core(u64 id)
    : m_id(id), m_device(0), m_ctl(0), m_regs(0), m_forward(0), m_window(0), m_window_size(0x80000000UL)
{
    m_blocks[0] = 0;
    m_blocks[1] = 0;
    m_blocks[2] = 0;
    m_blocks[3] = 0;
}

u32 sb_core::irq_of(int n)
{
    return n;
}

void sb_core::start()
{
    *reg32(m_regs->m_ea) = 1;
}

sb_core::~sb_core()
{
    for (int i = 0; i < 4; i++)
        if (m_blocks[i] != 0)
            delete m_blocks[i];
}

u32 sb_core::block_address(u64 index, int off)
{
    sb_reg_block *b = m_blocks[index];
    if (b == 0)
        return 0;
    return off + (u32)b->io_address();
}

void sb_core::write_40(u32 v)
{
    volatile u32 *r = reg32(m_regs->m_ea + 40);
    *r = v;
    (void)*r;
}

void sb_core::set_mode(int on)
{
    volatile u32 *r = reg32(m_regs->m_ea + 4);
    u32 v = *r;
    u32 n = v & ~1;
    if (on != 0)
        n = v | 1;
    *r = n;
    volatile u32 *c = reg32(m_regs->m_ea + 260);
    *c |= 0x80000000;
}

void sb_core::enable_errors()
{
    u64 base = m_regs->m_ea;
    *reg32(base + 1292) |= 14;
    *reg32(base + 1280) |= 14;
}

void sb_core::set_window(u32 index, u32 v)
{
    *reg32((u32)(index * 32 + 44) + m_regs->m_ea) = v & 0x1FF00000;
}

void sb_core::set_translation(int a, int b, u32 c)
{
    iosys_mapped_region *w = m_window;
    u32 hi = a;
    u32 lo = b;
    int flag = 0;
    u64 bus = w->m_region->m_base + w->m_offset;
    switch (a < 0) {
    case 1:
        lo = a;
        hi = b;
        flag = 4;
    }
    u32 io = bus & 0xFFFFFFF0;
    u64 base = w->m_ea;
    *reg32(base) = lo;
    u64 regs = m_regs->m_ea;
    *reg32(base + 4) = c | 0x80000000;
    *reg32(regs + 256) = io;
    (void)*reg32(regs + 256);
    *reg32(regs + 268) = io;
    (void)*reg32(regs + 268);
    *reg32(regs + 260) = (hi & 0x1FFFFF80) | 8 | flag;
    (void)*reg32(regs + 260);
}

void sb_core::disable_irq(u32 n)
{
    u32 mask = ~(1 << n);
    if (n > 7)
        return;
    u64 base = m_regs->m_ea;
    *reg32(base + 1288) &= mask;
    *reg32(base + 1292) &= mask;
    *reg32(base + 1320) &= mask;
    *reg32(base + 1324) &= mask;
    *reg32(base + 1328) &= mask;
}

void sb_core::route_irq(u32 n)
{
    u32 bit = 1 << n;
    u32 mask = ~bit;
    if (n > 7)
        return;
    u64 base = m_regs->m_ea;
    *reg32(base + 1288) &= mask;
    *reg32(base + 1292) &= mask;
    *reg32(base + 1320) &= mask;
    *reg32(base + 1324) &= mask;
    volatile u32 *r = reg32(base + 1328);
    *r = (*r & mask) | bit;
}

sb_dma_page::sb_dma_page(iosys_mapped_region *regs)
    : m_regs(regs), m_handle(0), m_size(4096), m_addr(0), m_io(0), m_bus(0)
{
}

sb_dma_page::~sb_dma_page()
{
}

int sb_dma_page::allocate()
{
    if (m_handle != 0)
        return -11;
    ioif_device *dev = get_ioif()->device(9);
    sb_bridge *bridge = get_ioif()->m_bridge;
    dev->map_reserved(m_size, &m_addr, &m_handle, 12, 0xE000000000000000UL);
    u64 io = m_handle->m_region->m_base + m_handle->m_offset;
    u64 bus = 0;
    m_io = io;
    if (io > 0x7FFFFFFF)
        bus = io - bridge->m_dma_offset + 0x500000000UL;
    m_bus = bus;
    return 0;
}

void sb_dma_page::write_control(u32 v)
{
    *reg32(m_regs->m_ea + 0xFE058) = v;
    eieio();
}

void sb_dma_page::enable(int on)
{
    u64 base = m_regs->m_ea;
    *reg32(base + 0xFB0F4) = on != 0 ? 0x20001834 : 0x20000034;
    eieio();
    u64 bus = m_bus;
    *reg32(base + 0xFB0C0) = bus >> 32;
    eieio();
    *reg32(base + 0xFB0C4) = bus;
    eieio();
}

void sb_dma_page::start(u64 src, u64 dst, u32 size)
{
    u64 base = m_regs->m_ea;
    *reg32(base + 0xFB154) = 65;
    eieio();
    volatile u32 *d = (volatile u32 *)m_addr;
    *d = (m_bus + 32) >> 32;
    *++d = m_bus + 32;
    *++d = src >> 32;
    *++d = src;
    *++d = dst >> 32;
    *++d = dst;
    *++d = 0;
    *++d = size;
    *++d = 0;
    *++d = 0;
    *++d = 15;
    *++d = 0xFF1F9038;
    *++d = 15;
    *++d = 0xFF1F9038;
    d[2] = 4;
    *++d = 0;
    *reg32(base + 0xFB0DC) = 0;
    eieio();
    *reg32(base + 0xFB0E4) = 8;
    eieio();
    *reg32(base + 0xFB0EC) = 8;
    eieio();
    volatile u32 *st = reg32(base + 0xFB0FC);
    *st = *st;
    eieio();
}

u32 sb_dma_page::status()
{
    return *reg32(m_regs->m_ea + 0xFB0FC);
}

void sb_dma_page::stop()
{
    u64 base = m_regs->m_ea;
    (void)*reg32(base + 0xFB154);
    u32 v = *reg32(base + 0xFB0FC);
    *reg32(base + 0xFB0F4) = v & 0xFFFFE2FF;
    eieio();
    (void)*reg32(base + 0xFB0FC);
}

u64 sb_epcic_driver::regs_base()
{
    return m_regs_base;
}

u64 sb_epcic_driver::window_size()
{
    return m_window_size;
}

u64 sb_epcic_driver::regs_size()
{
    return m_regs_size;
}

u64 sb_epcic_driver::dma_window_size()
{
    return m_dma_window_size;
}

static sb_epcic_driver *g_sb_epcic_driver;

sb_epcic_driver *get_sb_epcic_driver()
{
    return g_sb_epcic_driver;
}

void sb_epcic_driver::restart_link()
{
    u64 cfg = m_config->m_ea;
    volatile u32 *err = reg32(m_ctl->m_ea + 408);
    *reg32(cfg + EPCI_VCSR) = *reg32(cfg + EPCI_VCSR);
    *reg32(cfg + EPCI_VISTAT) = *reg32(cfg + EPCI_VISTAT);
    *reg32(cfg + EPCI_STATUS) = 0x200000;
    u32 v = *err & ~0x10000;
    *err = v;
    while (v != *err)
        ;
    cfg = m_config->m_ea;
    *reg32(cfg + EPCI_INTSET) = 0x13F011F;
    *reg32(cfg + EPCI_VIENAB) = 15;
}

u32 sb_epcic_driver::read(u64 addr, u64 size)
{
    u64 a = (addr & 0x7FFFFF) | m_config_base | 0x3000000;
    if (size == 1)
        return *(volatile u8 *)((a + m_ioif->m_sb_base) | 0x8000000000000000UL);
    if (size == 2)
        return *(volatile u16 *)((a + m_ioif->m_sb_base) | 0x8000000000000000UL);
    return *reg32(a + m_ioif->m_sb_base);
}

u32 sb_epcic_driver::read_own_config(u32 off)
{
    return 0xFFFFFFFF;
}

void sb_epcic_driver::write_own_config(u32 off, u32 value)
{
}

long sb_epcic_driver::payload_code(u32 bus, u32 dev)
{
    int i;
    for (i = 0; i < m_slot_count; i++)
        if (m_slots[i].bus == bus && m_slots[i].dev == dev)
            break;
    if (i >= m_slot_count)
        return 52;
    u32 p = m_slots[i].payload;
    if (p == 0)
        return 51;
    if (p == 1)
        return 52;
    long rc = 53;
    if (p != 2) {
        rc = 54;
        if (p != 3)
            return 51;
    }
    return rc;
}

long sb_epcic_driver::size_code(u32 size)
{
    long rc = 52;
    if (size == 256)
        return 51;
    if (size != 512) {
        rc = 53;
        if (size != 768) {
            rc = 54;
            if (size != 1024)
                return 51;
        }
    }
    return rc;
}

__attribute__((used)) inline pci_host::~pci_host()
{
}

int sb_epcic_driver::free_irq(ioif_irq *irq, u64 n)
{
    return m_device->free_irq(irq, n);
}

int sb_epcic_driver::request_irq(long (*fn)(void *), void *arg, u64 irq, ioif_irq **out)
{
    return m_device->request_irq(fn, arg, irq, out);
}

int sb_epcic_driver::get_ioid(u64 *out)
{
    return m_device->get_ioid(out);
}

int sb_epcic_driver::setup_bridge()
{
    if (m_state != 0)
        return -11;
    volatile iosys_mapped_region *ctl = m_ctl;
    volatile u32 *reset = reg32(ctl->m_ea + 408);
    *reset = 16;
    while (*reset != 16)
        ;
    u64 base = ctl->m_ea;
    *reset = 0;
    while (*reg32(base + 408) != 0)
        ;
    u64 regs = ctl->m_ea;
    *reg32(base + 48) = 0;
    *reg32(regs + 52) = 31;
    *reg32(regs + 56) = 31;
    *reg32(regs + 60) = 31;
    *reg32(regs + 16) = 0x80000001;
    *reg32(regs + 20) = 31;
    *reg32(regs + 24) = 31;
    *reg32(regs + 28) = 31;
    *reg32(regs + 32) = 31;
    u32 code = m_ioif->size_code(0x4000000);
    volatile u32 *cfg = reg32(m_ctl->m_ea + 360);
    *cfg = (code & 0x1F8) | (*cfg & 0xE07) | 0x4000400;
    (void)*cfg;
    while ((*cfg & 0xFFFFF000) != 0x4000000)
        ;
    m_config_base = *cfg & 0xFC000000;
    code = m_ioif->size_code(m_regs_size);
    ctl = m_ctl;
    u64 rb = m_regs_base;
    volatile u32 *mem = reg32(ctl->m_ea + 352);
    *mem = (code & 0x1F8) | ((*mem & 0xFE07) | (rb & 0xFFFF0000) | 0x400);
    while ((*mem & 0xFFFF0000) != rb)
        ;
    volatile iosys_mapped_region *c = m_config;
    volatile u32 *r424 = reg32(ctl->m_ea + 424);
    u64 cb = c->m_ea;
    volatile u32 *link = reg32(cb + EPCI_CKCTRL);
    *reg32(cb + EPCI_ECMODE) = 0x40001;
    *r424 = 0;
    *link = 0;
    *link = 257;
    *link = 0x10101;
    while (*link != 0x10101)
        ;
    volatile u32 *r2060 = reg32(c->m_ea + EPCI_ABTSET);
    *reg32(cb + EPCI_CLKRST) = 0;
    *r2060 = 0xF1F001F;
    m_state = 1;
    return 0;
}

int sb_epcic_driver::pre_initialize()
{
    int rc = m_device->map_mmio_slot_locked(0, &m_ctl, 0);
    if (rc != 0) {
        console_puts("can't get PCI sconfig_region\n");
        return rc;
    }
    rc = m_device->map_mmio_slot_locked(1, &m_config, 0);
    if (rc != 0) {
        console_puts("can't get PCI mmio_region\n");
        return rc;
    }
    rc = m_device->map_mmio_slot_locked(2, &m_memory, 0);
    if (rc != 0) {
        console_puts("can't get PCI memory region\n");
        return rc;
    }
    loader_param_table *t = loader_params();
    u64 retry;
    if (t != 0 && (u8)loader_param_get(t, "sys.lv1.iosys.pci.retry", &retry) != 0) {
        m_retry = (u8)retry;
        if ((u8)retry != 0) {
            console_puts("sys.lv1.iosys.pci.retry is ");
            g_console.set_base(10);
            put_long(m_retry);
            console_puts("\n");
        }
    }
    m_chip = m_ioif->chip_id_word();
    m_slot_count = 4;
    m_slots[0].bus = 0;
    m_slots[0].dev = 5;
    m_slots[0].payload = 3;
    m_slots[1].bus = 0;
    m_slots[1].dev = 6;
    m_slots[1].payload = 0;
    m_slots[2].bus = 0;
    m_slots[2].dev = 7;
    m_slots[2].payload = 1;
    m_slots[3].bus = 0;
    m_slots[3].dev = 8;
    m_slots[3].payload = 2;
    return 0;
}

int sb_epcic_driver::clear()
{
    *reg32(m_config->m_ea + EPCI_CKCTRL) = 0;
    return 0;
}

void sb_epcic_driver::quiesce()
{
    u64 cfg = m_config->m_ea;
    u64 ctl = m_ctl->m_ea;
    *reg32(cfg + EPCI_INTSET) = 0;
    *reg32(cfg + EPCI_VIENAB) = 0;
    *reg32(ctl + 408) |= 0x10000;
}

static inline bool maps_bus(iosys_mapped_region *m, u64 bus)
{
    u64 a = m->bus_address();
    return a <= bus && a + m->m_size > bus;
}

static inline bool holds(iosys_reserved_region *r, u64 bus)
{
    return r->m_base <= bus && r->m_base + r->m_size > bus;
}

int sb_epcic_driver::check_address2(u64 addr)
{
    iosys_mapped_region *m = m_memory;
    if (m != 0) {
        if (maps_bus(m, addr))
            return 0;
    }
    return -17;
}

int sb_epcic_driver::check_address(u64 addr)
{
    iosys_mapped_region *m = m_memory;
    if (m != 0) {
        if (maps_bus(m, addr))
            return 0;
    }
    return -17;
}

int sb_epcic_driver::check_range(u64 addr, u64 size)
{
    spin_lock::guard g(&m_lock);
    iosys_mapped_region *m = m_memory;
    int rc = -6;
    if (m != 0) {
        if (!maps_bus(m, addr) || !maps_bus(m, addr + size - 1))
            return -17;
        rc = 0;
    }
    return rc;
}

int sb_epcic_driver::stop()
{
    int rc = -11;
    if (m_state == 2) {
        u64 cfg = m_config->m_ea;
        volatile u32 *ctl = reg32(cfg + EPCI_CLKRST);
        *reg32(cfg + EPCI_INTSET) = 0;
        *reg32(cfg + EPCI_VIENAB) = 0;
        volatile u32 *r4 = reg32(cfg + EPCI_CNF04);
        u32 v = *ctl & ~0x100;
        *ctl = v;
        u32 cmd = *r4;
        *r4 = cmd & ~4;
        *r4 = cmd & ~6;
        volatile u32 *link = reg32(cfg + EPCI_CKCTRL);
        *link = *link & ~0x20000;
        u32 off = v & ~1;
        *ctl = off;
        *ctl = off & ~0x200;
        m_state = 1;
        rc = 0;
    }
    return rc;
}

sb_epcic_driver::~sb_epcic_driver()
{
    if (m_ctl != 0)
        m_device->unmap_mmio_mapping(m_ctl);
    if (m_config != 0)
        m_device->unmap_mmio_mapping(m_config);
    if (m_memory != 0)
        m_device->unmap_mmio_mapping(m_memory);
}

int sb_epcic_driver::translate_mmio(u64 addr, u64 *out)
{
    iosys_mapped_region *m = m_memory;
    if (maps_bus(m, addr)) {
        *out = addr - m->bus_address() + m->m_ea;
        return 0;
    }
    if (get_dbgcard_bridge() != 0 && addr > 0x1BFFFFFF && addr <= 0x1EFFFFFF) {
        *out = addr + ioif1_address(loader_params());
        return 0;
    }
    return -17;
}

void sb_epcic_driver::write(u64 addr, u64 value, u64 size)
{
    u64 a = (addr & 0x7FFFFF) | m_config_base | 0x3000000;
    if (size == 1)
        *(volatile u8 *)((a + m_ioif->m_sb_base) | 0x8000000000000000UL) = value;
    else if (size == 2)
        *(volatile u16 *)((a + m_ioif->m_sb_base) | 0x8000000000000000UL) = value;
    else
        *reg32(a + m_ioif->m_sb_base) = value;
}

int sb_epcic_driver::translate(u64 addr, u64 size, u64 c, u64 *out)
{
    iosys_mapped_region *m = m_memory;
    if (m != 0) {
        if (maps_bus(m, addr) && maps_bus(m, addr + size - 1)) {
            *out = addr - m->bus_address() + m->m_ea;
            return 0;
        }
    }
    return -17;
}

sb_epcic_driver::sb_epcic_driver(ioif_device *dev, ioif *io)
    : m_regs_base(0), m_regs_size(0), m_window_size(0), m_dma_window_size(0), m_state(0),
      m_ioif(io), m_chip(0xFFFFFFFF), m_ctl(0), m_config(0), m_memory(0), m_retry(0),
      m_slot_count(0)
{
    g_sb_epcic_driver = this;
    m_device = dev;
    dev->region_base(2, &m_regs_base);
    dev->region_size(2, &m_regs_size);
    dev->window_size(&m_window_size);
    dev->dma_window_size(&m_dma_window_size);
    for (int i = 0; i < 16; i++)
        m_maps[i] = 0;
}

void sb_epcic_driver::set_windows(u32 size)
{
    u32 v = *reg32(m_ctl->m_ea + 352) & 0xFFFF0000;
    u32 lo = m_device->address_bits(size);
    u32 end = (v + size) & 0xFFFFF000;
    u32 hi = m_device->address_bits(m_regs_size - size);
    u64 regs = m_ctl->m_ea;
    *reg32(regs + 48) = v | lo;
    *reg32(regs + 52) = end | hi;
}

static inline bool config_address(sb_epcic_driver *d, u32 bus, u32 dev, u32 fn, u32 off,
                                  u64 *out)
{
    if ((u32)(d->m_chip - 0x1000101) <= 1) {
        int i;
        for (i = 0; i < d->m_slot_count; i++)
            if (d->m_slots[i].bus == bus && d->m_slots[i].dev == dev)
                break;
        if (i >= d->m_slot_count)
            return false;
    }
    if (bus == 0)
        *out = (((u64)dev << 11) & 0xF800) | d->m_config_base | (((u64)fn << 8) & 0x700)
            | (off & 0xFC);
    else
        *out = (((u64)bus << 16) & 0xFF0000) | d->m_config_base | (((u64)dev << 11) & 0xF800)
            | (((u64)fn << 8) & 0x700) | (off & 0xFC) | 0x1000000;
    return true;
}

u32 sb_epcic_driver::write_config(u32 bus, u32 dev, u32 fn, u32 off, u32 value)
{
    if (m_state != 2)
        return 0;
    u64 a;
    if (!config_address(this, bus, dev, fn, off, &a))
        return 0;
    *reg32(a + m_ioif->m_sb_base) = value;
    return a;
}

u32 sb_epcic_driver::read_config(u32 bus, u32 dev, u32 fn, u32 off)
{
    if (m_state != 2)
        return 0xFFFFFFFF;
    u64 a;
    if (!config_address(this, bus, dev, fn, off, &a))
        return 0xFFFFFFFF;
    return *reg32(a + m_ioif->m_sb_base);
}

int sb_epcic_driver::io_address(u64 addr, u64 *out)
{
    spin_lock::guard g(&m_lock);
    for (int i = 0; i < 16; i++) {
        if (holds(m_maps[i], addr))
            return m_device->translate(addr, out);
    }
    return -6;
}

int sb_epcic_driver::unmap(u64 addr)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region **p = m_maps;
    u64 i;
    iosys_reserved_region *r;
    for (i = 0; i < 16; i++) {
        r = *p++;
        if (r->m_base == addr)
            break;
    }
    if (i > 15)
        return -6;
    int rc = m_device->release_dma_locked(r);
    m_maps[i] = 0;
    return rc;
}

int sb_epcic_driver::unmap_dma(u64 addr, u64 size, u64 arg)
{
    spin_lock::guard g(&m_lock);
    u64 i = 0;
    iosys_reserved_region **p;
    iosys_reserved_region *r;
    for (p = m_maps; p != m_maps + 16; p++, i++) {
        r = *p;
        if (holds(r, addr) && holds(r, addr + size - 1))
            break;
    }
    int rc = -6;
    if (i <= 15) {
        iosys_mapped_region *map = r->find_bus(addr);
        m_maps[i]->find_ea(arg);
        if (map != 0)
            rc = m_device->unmap_dma_locked(map);
    }
    return rc;
}

int sb_epcic_driver::map_dma(u64 addr, u64 size, u64 flags, u64 *out)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region **p = m_maps;
    u64 i;
    iosys_reserved_region *r;
    for (i = 0; i < 16; i++) {
        r = *p++;
        if (__builtin_expect(r != 0, 1) && holds(r, addr) && holds(r, addr + size - 1))
            break;
    }
    if (i > 15)
        return -6;
    iosys_mapped_region *m;
    return m_device->map_dma_locked(r, addr - r->m_base, size, out, &m,
                                    0xE000000000000000UL, 0);
}

int sb_epcic_driver::map(u64 size, u64 *out, u64 shift)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region **p = m_maps;
    u64 i;
    iosys_reserved_region *r;
    for (i = 0; i < 16; i++) {
        r = *p++;
        if (r == 0)
            break;
    }
    if (i > 15)
        return -2;
    int rc = m_device->reserve_dma_locked(size, &m_maps[i], shift, 0);
    if (rc == 0) {
        *out = m_maps[i]->m_base;
        return 0;
    }
    *out = 0;
    return rc;
}

int sb_epcic_driver::start()
{
    if (m_state != 1)
        return -11;
    volatile iosys_mapped_region *c = m_config;
    u64 cb = c->m_ea;
    volatile u32 *ctl = reg32(cb + EPCI_CLKRST);
    u64 link = *reg32(cb + EPCI_CKCTRL);
    u32 v = *ctl;
    u32 on = v | 0x201;
    *ctl = v | 0x200;
    *ctl = on;
    while (on != *ctl)
        ;
    u64 b = c->m_ea;
    link |= 0x20000;
    *reg32(cb + EPCI_CKCTRL) = link;
    while (link != *reg32(b + EPCI_CKCTRL))
        ;
    u64 b2 = c->m_ea;
    *reg32(b + EPCI_CNTOPT) = 7;
    while (*reg32(b2 + EPCI_CNTOPT) != 7)
        ;
    u64 regs = c->m_ea;
    *reg32(b2 + EPCI_VRDCOUNT) = 2;
    *reg32(regs + EPCI_VCSR) = 0;
    *reg32(regs + EPCI_PVBAT) = (u32)m_window_size;
    *reg32(regs + EPCI_VPMBAT) = 0;
    *reg32(regs + EPCI_BAM0) = 0xE0000000;
    *reg32(regs + EPCI_BAM1) = 0xE0000000;
    *reg32(regs + EPCI_BAM2) = 0xC0000000;
    *reg32(regs + EPCI_STATUS) = *reg32(regs + EPCI_STATUS);
    *reg32(regs + EPCI_VISTAT) = *reg32(regs + EPCI_VISTAT);
    *reg32(regs + EPCI_INTSET) = 0x13F011F;
    *reg32(regs + EPCI_VIENAB) = 15;
    *reg32(regs + EPCI_CNF10) = (u32)m_window_size;
    *reg32(regs + EPCI_CNF14) = (u32)m_window_size + 0x20000000;
    *reg32(regs + EPCI_CNF18) = (u32)m_window_size + 0x40000000;
    *reg32(regs + EPCI_CNF3C) = 0;
    volatile u32 *r4 = reg32(regs + EPCI_CNF04);
    *reg32(regs + EPCI_CNF40) = (m_retry << 8) | 0x20;
    u32 go = on | 0x100;
    u32 w = *r4;
    *r4 = w | 2;
    *r4 = w | 6;
    *reg32(regs + EPCI_CLKRST) = go;
    iosys_delay(5);
    c = m_config;
    u64 b3 = c->m_ea;
    while (go != *reg32(b3 + EPCI_CLKRST))
        ;
    u64 b4 = c->m_ea;
    volatile u32 *err = reg32(m_ctl->m_ea + 408);
    *reg32(b3 + EPCI_INTSET) |= 15;
    *reg32(b4 + EPCI_VCSR) = *reg32(b4 + EPCI_VCSR);
    *reg32(b4 + EPCI_VISTAT) = *reg32(b4 + EPCI_VISTAT);
    *reg32(b4 + EPCI_STATUS) = 0x200000;
    u32 e = *err & ~0x10000;
    *err = e;
    while (e != *err)
        ;
    u64 b5 = c->m_ea;
    *reg32(b5 + EPCI_INTSET) = 0x13F011F;
    *reg32(b5 + EPCI_VIENAB) = 15;
    m_state = 2;
    return 0;
}

int sb_epcic_driver::initialize()
{
    if (m_state != 0) {
        console_puts("sb_epcic_driver::initialize. wrong state\n");
        return -11;
    }
    int rc = pre_initialize();
    if (rc != 0) {
        console_puts("pre_initialize error\n");
        return rc;
    }
    int result = -16;
    u32 link = *reg32(m_config->m_ea + EPCI_CKCTRL);
    rc = setup_bridge();
    const char *msg;
    if (rc != 0) {
        msg = "sb_epcic_driver  1st step error:0x";
        goto fail;
    }
    if (((link >> 8) | link) & 1) {
        result = 0;
        rc = start();
        if (rc != 0) {
            msg = "sb_epcic_driver  2nd step error:0x";
            goto fail;
        }
    }
    return result;
fail:
    console_puts(msg);
    g_console.set_base(16);
    put_long(rc);
    console_puts("\n");
    return rc;
}

sdmac::sdmac(ioif *io, ioif_device *dev)
    : m_ioif(io), m_device(dev), m_regs(0), m_ctl(0), m_descriptors(0)
{
    for (int i = 0; i < 4; i++) {
        m_channel_offset[i] = i * 4096;
        m_irq_numbers[i] = i;
        m_irqs[i] = 0;
    }
}

sdmac::~sdmac()
{
    m_device->unmap_mmio_mapping(m_regs);
    m_device->unmap_mmio_mapping(m_ctl);
    m_device->release(m_descriptors);
    for (int i = 0; i < 4; i++)
        m_device->free_irq(m_irqs[i], m_irq_numbers[i]);
}

void sdmac::wait(u64 n)
{
    volatile u32 *r = reg32(n * 32 + m_descriptors->m_ea + 16);
    while ((*r & 0x8000000) == 0)
        __asm__ volatile("");
}

static inline volatile u32 *desc_word(u64 base, u64 off, u64 k)
{
    u64 word = base + k;
    return reg32(off + word);
}

void sdmac::end_chain(u64 n)
{
    u64 off = n * 32;
    u64 base = m_descriptors->m_ea;
    *desc_word(base, off, 0) = 0;
    *desc_word(base, off, 4) = 0;
    *desc_word(base, off, 8) = 0;
    *desc_word(base, off, 12) = 0;
    *desc_word(base, off, 16) = 0xA0000000;
    eieio();
}

int sdmac::set_descriptor(u64 n, u32 src, u32 dst, u32 size)
{
    if ((u32)n > 126)
        return -2;
    u64 off = (u64)(u32)n * 32;
    u64 next = (u64)(u32)(n + 1) * 32;
    iosys_mapped_region *d = m_descriptors;
    u64 base = d->m_ea;
    *desc_word(base, off, 0) = src;
    *desc_word(base, off, 4) = dst;
    *desc_word(base, off, 8) = size;
    *desc_word(base, off, 12) = d->m_region->m_base + d->m_offset + next;
    *desc_word(base, off, 16) = 0xA0000000;
    *desc_word(base, off, 20) = 0;
    *desc_word(base, off, 24) = 0;
    *desc_word(base, off, 28) = 0;
    eieio();
    return 0;
}

void sdmac::start(u64 channel, int wait)
{
    volatile iosys_mapped_region *ctl = m_ctl;
    u64 off = channel << 12;
    volatile u32 *mask = reg32(channel * 8 + m_ioif->m_sb_base + 0x8200);
    u64 ea = ctl->m_ea;
    *reg32(off + ea) = m_descriptors->m_region->m_base + m_descriptors->m_offset;
    *mask = (*mask & ~0x30000000) | 0x10000000;
    m_done = false;
    *reg32(off + ea + 16) = 1;
    if (wait != 0) {
        volatile u32 *go = reg32(off + 4 + ctl->m_ea);
        *go = 0x40000002;
        eieio();
        *go = 0xC0000002;
    } else {
        volatile u32 *go = reg32(off + 4 + ctl->m_ea);
        *go = 2;
        eieio();
        *go = 0x80000002;
    }
}

int sdmac::init()
{
    m_device->map_mmio_slot_locked(0, &m_regs, 0);
    m_device->map_mmio_slot_locked(1, &m_ctl, 0);
    u64 addr = 0;
    m_device->map_reserved(4096, &addr, &m_descriptors, 12, 0xE000000000000000UL);
    m_device->request_irq(channel0_done, this, m_irq_numbers[0], &m_irqs[0]);
    m_device->request_irq(channel1_done, this, m_irq_numbers[1], &m_irqs[1]);
    m_device->request_irq(channel2_done, this, m_irq_numbers[2], &m_irqs[2]);
    int rc = m_device->request_irq(channel3_done, this, m_irq_numbers[3], &m_irqs[3]);
    u64 sb = m_ioif->m_sb_base;
    volatile u32 *t0 = reg32(sb + 0x8200);
    volatile u32 *t1 = reg32(m_ioif->m_sb_base + 0x8208);
    volatile u32 *t2 = reg32(m_ioif->m_sb_base + 0x8210);
    volatile u32 *t3 = reg32(m_ioif->m_sb_base + 0x8218);
    *t0 = (*t0 & ~0x30000000) | 0x10000000;
    *t1 = (*t1 & ~0x30000000) | 0x10000000;
    *t2 = (*t2 & ~0x30000000) | 0x10000000;
    *t3 = (*t3 & ~0x30000000) | 0x10000000;
    u32 w = m_device->address_bits(0x20000000) | 0x20000000;
    u64 regs = m_regs->m_ea;
    *reg32(regs + 16) = w;
    *reg32(regs + 20) = 31;
    *reg32(regs + 24) = 31;
    *reg32(regs + 28) = 31;
    (void)*reg32(regs + 392);
    (void)*reg32(regs + 136);
    u32 x = m_device->address_bits(0x80000000) | 0x80000000;
    volatile iosys_mapped_region *r = m_regs;
    volatile iosys_mapped_region *c = m_ctl;
    u64 rb = r->m_ea;
    u64 cb = c->m_ea;
    *reg32(rb + 160) = x;
    *reg32(rb + 164) = 31;
    *reg32(rb + 168) = x;
    *reg32(rb + 172) = 31;
    *reg32(rb + 176) = x;
    *reg32(rb + 180) = 31;
    *reg32(rb + 184) = x;
    *reg32(rb + 188) = 31;
    (void)*reg32(rb + 368);
    for (u64 off = 0; off != 0x4000; off += 4096) {
        *reg32(cb + off + 4080) = 0x10100;
        while ((*reg32(cb + off + 4080) & 0x10000) == 0)
            ;
        u64 b = c->m_ea;
        u64 o = off + 4064;
        *reg32(cb + o) = 0x10000;
        while ((*reg32(o + b) & 0x10000) == 0)
            ;
        *reg32(off + b + 28) = 255;
    }
    *reg32(r->m_ea + 136) = 0x73727170;
    return rc;
}

long sdmac::channel3_done(void *self)
{
    sdmac *s = (sdmac *)self;
    volatile u32 *r = reg32(s->m_ctl->m_ea + 0x3018);
    *r = *r;
    eieio();
    s->m_done = true;
    return 0;
}

long sdmac::channel2_done(void *self)
{
    sdmac *s = (sdmac *)self;
    volatile u32 *r = reg32(s->m_ctl->m_ea + 0x2018);
    *r = *r;
    eieio();
    s->m_done = true;
    return 0;
}

long sdmac::channel1_done(void *self)
{
    sdmac *s = (sdmac *)self;
    volatile u32 *r = reg32(s->m_ctl->m_ea + 0x1018);
    *r = *r;
    eieio();
    s->m_done = true;
    return 0;
}

long sdmac::channel0_done(void *self)
{
    sdmac *s = (sdmac *)self;
    volatile u32 *r = reg32(s->m_ctl->m_ea + 0x18);
    *r = *r;
    eieio();
    s->m_done = true;
    return 0;
}
