#define IOSYS_PCIE_ROOT
#include "iosys_sb_epcic.h"
#include "io_allocater.h"
#include "iosys_raw.h"

enum {
    PEXCADRS = 0x000, PEXCWDATA = 0x004, PEXCRDATA = 0x008,
    PEXDADRS = 0x010, PEXDCMND = 0x014, PEXDWDATA = 0x018, PEXDRDATA = 0x01C,
    PEXTIDMAP = 0x024, PEXINTMASK = 0x028, PEXAERRMASK = 0x030, PEXPRERRMASK = 0x040,
    PEXVDMASK = 0x050, PEXPHYPLLST = 0x070
};

#define PEXCCRCTRL_PEXAOCKEN    SCC_CKCTRL_OCLKEN
#define PEXCCRCTRL_PEXPHYPLLEN  SCC_CKCTRL_CRST0
#define PEXCCRCTRL_PEXIPCONTEN  SCC_CKCTRL_CRST1
#define PEXCCRCTRL_PEXIPCOREEN  SCC_CKCTRL_ATARESET

enum { PCIEXC_LE_CHIP = 0x01000101 };

pcie_root *g_pcie_root;

static inline volatile u32 *reg32(u64 addr)
{
    return (volatile u32 *)(addr | 0x8000000000000000UL);
}

static inline void eieio()
{
    __asm__ volatile("eieio");
}

static inline u32 swab32(u32 v)
{
    u32 r;
    __asm__ volatile("lwbrx %0,0,%1" : "=r"(r) : "r"(&v), "m"(v) : "memory");
    return r;
}

#define PCIEXC_BIG_ENDIAN(root) ((u32)((root)->m_chip - PCIEXC_LE_CHIP) > 1)

static inline void write_ctl(pcie_root *root, u32 off, u32 v)
{
    if (!PCIEXC_BIG_ENDIAN(root))
        v = swab32(v);
    *reg32(root->m_ctl->m_ea + off) = v;
    eieio();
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

pcie_root *get_pcie_root()
{
    return g_pcie_root;
}

void pcie_root::v216()
{
}

void pcie_root::v224()
{
}

void pcie_root::v232()
{
}

void pcie_root::v240()
{
}

void pcie_root::v248()
{
}

void pcie_root::v256()
{
}

void pcie_root::v264()
{
}

void pcie_root::v272()
{
}

long pcie_root::size_code(u32 size)
{
    long code = 57;
    if (size == 256)
        return 56;
    if (size != 512) {
        code = 58;
        if (size != 768) {
            code = 59;
            if (size != 1024)
                return 56;
        }
    }
    return code;
}

int pcie_root::free_irq(ioif_irq *irq, u64 n)
{
    return m_device->free_irq(irq, n);
}

int pcie_root::request_irq(long (*fn)(void *), void *arg, u64 irq, ioif_irq **out)
{
    return m_device->request_irq(fn, arg, irq, out);
}

int pcie_root::get_ioid(u64 *out)
{
    return m_device->get_ioid(out);
}

int pcie_root::bring_up()
{
    *reg32(m_ctl->m_ea + SCC_CKCTRL) = 0;
    eieio();
    iosys_udelay(500);
    u32 code = m_ioif->size_code(m_regs_size);
    volatile u32 *r168 = reg32(m_cfg->m_ea + 360);
    *r168 = (code & 0x1F8) | ((*r168 & 0xFE07) | ((u32)m_regs_base & 0xFFFF0000) | 0x400);
    u32 bits = m_device->address_bits(m_dma_window_size);
    u64 cfg = m_cfg->m_ea;
    *reg32(cfg + 16) = bits | ((u32)m_window_size & 0xFFFFF000);
    *reg32(cfg + 20) = 31;
    *reg32(cfg + 24) = 31;
    *reg32(cfg + 28) = 31;
    *reg32(cfg + 32) = 31;
    *reg32(cfg + 48) = 0;
    *reg32(cfg + 52) = 31;
    *reg32(cfg + 56) = 31;
    *reg32(cfg + 60) = 31;
    if (m_chip == PCIEXC_LE_CHIP)
        *reg32(cfg + 392) = 0x4C484400;
    u64 ctl = m_ctl->m_ea;
    *reg32(ctl + SCC_ECMODE) = SCC_ECMODE_ALL_8BIT;
    eieio();
    volatile u32 *ckctrl = reg32(ctl + SCC_CKCTRL);
    *ckctrl = PEXCCRCTRL_PEXAOCKEN;
    eieio();
    *ckctrl = PEXCCRCTRL_PEXIPCONTEN | PEXCCRCTRL_PEXAOCKEN;
    eieio();
    write_own_config(0x7F0, 0);
    write_own_config(0x7F0, 0x5302000);
    write_own_config(0x7F0, 0x7302000);
    iosys_udelay(200);
    *reg32(m_ctl->m_ea + SCC_CKCTRL) = PEXCCRCTRL_PEXPHYPLLEN | PEXCCRCTRL_PEXIPCONTEN
                                       | PEXCCRCTRL_PEXAOCKEN;
    eieio();
    int tries = 0;
    iosys_udelay(200);
    for (;;) {
        u32 pll = *reg32(m_ctl->m_ea + PEXPHYPLLST);
        if (!PCIEXC_BIG_ENDIAN(this))
            pll = swab32(pll);
        if ((pll & 1) != 0)
            break;
        iosys_udelay(1000);
        if (__builtin_expect(tries++ == 100, 0))
            return -1;
    }
    if (tries > 100)
        return -1;
    if (!PCIEXC_BIG_ENDIAN(this)) {
        write_own_config(0x7F0, 0);
        write_own_config(0x7F0, 0x5FD0100);
        write_own_config(0x7F0, 0x7FD0100);
    }
    write_ctl(this, PEXTIDMAP, !PCIEXC_BIG_ENDIAN(this) ? 0 : 0xE100);
    write_ctl(this, 0x80C, 1);
    write_ctl(this, PEXINTMASK, 0xE7FF);
    write_ctl(this, PEXAERRMASK, 0xFF00FF);
    write_ctl(this, PEXPRERRMASK, 0x1000F);
    write_ctl(this, PEXVDMASK, 1);
    write_own_config(0x108, 0x1FF011);
    write_own_config(0x114, 0x11C1);
    write_own_config(0x220, (u32)m_regs_base & 0xFFFFF000);
    write_own_config(0x224, (((u32)m_regs_size & 0xFFFFF000) + (((u32)m_regs_base & 0xFFFFF000) + 16))
                            & 0xFFFFFFF0);
    for (u32 off = 0x228; off <= 0x25C; off += 4)
        write_own_config(off, 0);
    write_own_config(0x500, 55);
    write_own_config(0x504, 0x3847);
    write_own_config(0x508, 0x8000487F);
    write_own_config(0x50C, 62);
    write_own_config(0x510, 0x3F3F);
    write_own_config(0x514, 0x8000407F);
    write_own_config(0x700, 0xD070000);
    write_own_config(0x708, 0x5DD);
    write_own_config(0x710, 1);
    write_own_config(0x714, 32);
    write_own_config(0x778, 0x1F000000);
    write_own_config(0x780, 32);
    write_own_config(0x784, 0x1F4);
    write_own_config(0x788, 0x3D090);
    write_own_config(0x78C, 3);
    if (!PCIEXC_BIG_ENDIAN(this))
        write_own_config(0x774, 31);
    write_ctl(this, SCC_CKCTRL, PEXCCRCTRL_PEXIPCOREEN | PEXCCRCTRL_PEXIPCONTEN
                                | PEXCCRCTRL_PEXPHYPLLEN | PEXCCRCTRL_PEXAOCKEN);
    int n = 0;
    iosys_delay(80);
    write_own_config(0x544, 1);
    write_own_config(0x530, 1);
    for (;;) {
        u32 status = read_own_config(0x158);
        bool last = n++ == 10000;
        if ((status & 0x20000) == 0)
            break;
        if (__builtin_expect(last, 0))
            return -2;
    }
    write_own_config(0x4, 0x100007);
    write_own_config(0x18, 0xFF0100);
    write_own_config(0x1C, 0x101);
    write_own_config(0x20, 0xFFF00000);
    write_own_config(0x30, 0xFFF00000);
    if (m_chip == PCIEXC_LE_CHIP)
        write_own_config(0x50, 0);
    write_own_config(0x800, 15);
    write_own_config(0x118, 0);
    write_own_config(0x14C, 0);
    write_own_config(0x154, 0x800000FF);
    write_own_config(0x160, 0x1000000);
    int rc = -4;
    if ((read_own_config(0x70C) & 0xF00) != 0x500)
        return rc;
    return (((int)((read_own_config(0x50) & 0xF00000 ^ 0x400000) - 1) >> 31) & 3) - 3;
}

void pcie_root::write_own_config(u32 off, u32 value)
{
    u32 addr = (off & 0xFFC) | 0xFB0000;
    if (!PCIEXC_BIG_ENDIAN(this))
        addr = swab32(addr);
    *reg32(m_ctl->m_ea + PEXCADRS) = addr;
    eieio();
    if (!PCIEXC_BIG_ENDIAN(this))
        value = swab32(value);
    *reg32(m_ctl->m_ea + PEXCWDATA) = value;
    eieio();
}

int pcie_root::stop()
{
    write_ctl(this, PEXINTMASK, 0);
    write_ctl(this, PEXAERRMASK, 0);
    write_ctl(this, PEXPRERRMASK, 0);
    u32 v = 0;
    if (!PCIEXC_BIG_ENDIAN(this))
        v = swab32(v);
    u64 ctl = m_ctl->m_ea;
    *reg32(ctl + PEXVDMASK) = v;
    eieio();
    *reg32(ctl + SCC_CKCTRL) = 0;
    eieio();
    m_started = false;
    return 0;
}

int pcie_root::start()
{
    if (m_started)
        return -11;
    int rc = bring_up();
    for (int tries = 0; rc < 0; tries++) {
        rc = bring_up();
        if (rc < 0 && tries == 4) {
            if (rc != -3)
                return rc;
            rc = 0;
            break;
        }
    }
    if (rc != 0)
        return rc;
    m_started = true;
    return 0;
}

int pcie_root::init()
{
    int rc = -2;
    if (m_device->map_mmio_slot_locked(0, &m_cfg, 0) == 0
        && m_device->map_mmio_slot_locked(1, &m_ctl, 0) == 0
        && m_device->map_mmio_slot_locked(2, &m_memory, 0) == 0) {
        m_chip = m_ioif->chip_id_word();
        rc = 0;
    }
    return rc;
}

int pcie_root::check_address2(u64 addr)
{
    iosys_mapped_region *m = m_memory;
    int rc = -6;
    if (m != 0) {
        rc = 0;
        if (!maps_bus(m, addr))
            rc = -17;
    }
    return rc;
}

int pcie_root::check_address(u64 addr)
{
    iosys_mapped_region *m = m_memory;
    int rc = -6;
    if (m != 0) {
        rc = 0;
        if (!maps_bus(m, addr))
            rc = -17;
    }
    return rc;
}

int pcie_root::translate(u64 addr, u64 size, u64 c, u64 *out)
{
    iosys_mapped_region *m = m_memory;
    int rc = -6;
    if (m != 0) {
        rc = -17;
        if (maps_bus(m, addr) && maps_bus(m, addr + size - 1)) {
            *out = addr - m->bus_address() + m->m_ea;
            rc = 0;
        }
    }
    return rc;
}

inline pci_host::~pci_host()
{
}

pcie_root::~pcie_root()
{
    if (m_cfg != 0)
        m_device->unmap_mmio_mapping(m_cfg);
    if (m_ctl != 0)
        m_device->unmap_mmio_mapping(m_ctl);
    if (m_memory != 0)
        m_device->unmap_mmio_mapping(m_memory);
}

int pcie_root::translate_mmio(u64 addr, u64 *out)
{
    iosys_mapped_region *m = m_memory;
    int rc = -17;
    if (maps_bus(m, addr)) {
        *out = addr - m->bus_address() + m->m_ea;
        rc = 0;
    }
    return rc;
}

pcie_root::pcie_root(ioif_device *dev, ioif *io)
    : m_regs_base(0), m_regs_size(0), m_window_size(0), m_dma_window_size(0), m_started(false),
      m_ioif(io), m_chip(0xFFFFFFFF), m_cfg(0), m_ctl(0), m_memory(0)
{
    g_pcie_root = this;
    m_device = dev;
    dev->region_base(2, &m_regs_base);
    dev->region_size(2, &m_regs_size);
    dev->window_size(&m_window_size);
    dev->dma_window_size(&m_dma_window_size);
    for (int i = 0; i < 32; i++)
        m_maps[i] = 0;
}

static inline bool has_device(pcie_root *root, u32 bus, u32 dev, u32 fn)
{
    if (!PCIEXC_BIG_ENDIAN(root) && (bus != 1 || (dev | fn) != 0))
        return false;
    if (bus == 1 && dev != 0)
        return false;
    return true;
}

static inline u32 config_address(u32 bus, u32 dev, u32 fn, u32 off)
{
    return (bus << 20) + (dev << 15) + (fn << 12) + (off & 0xFFC);
}

u32 pcie_root::read_config(u32 bus, u32 dev, u32 fn, u32 off)
{
    if (!m_started)
        return 0xFFFFFFFF;
    if (!has_device(this, bus, dev, fn))
        return 0xFFFFFFFF;
    u32 addr = config_address(bus, dev, fn, off);
    spin_lock::guard g(&m_lock);
    write_ctl(this, PEXDADRS, addr);
    u32 cmd = 250;
    if (!PCIEXC_BIG_ENDIAN(this))
        cmd = swab32(cmd);
    u64 ctl = m_ctl->m_ea;
    *reg32(ctl + PEXDCMND) = cmd;
    eieio();
    eieio();
    u32 v = *reg32(ctl + PEXDRDATA);
    if (!PCIEXC_BIG_ENDIAN(this))
        v = swab32(v);
    return v;
}

u32 pcie_root::read_own_config(u32 off)
{
    u32 addr = (off & 0xFFC) | 0xFA0000;
    if (!PCIEXC_BIG_ENDIAN(this))
        addr = swab32(addr);
    u64 ctl = m_ctl->m_ea;
    *reg32(ctl + PEXCADRS) = addr;
    eieio();
    u32 v = *reg32(ctl + PEXCRDATA);
    if (!PCIEXC_BIG_ENDIAN(this))
        v = swab32(v);
    return v;
}

u32 pcie_root::write_config(u32 bus, u32 dev, u32 fn, u32 off, u32 value)
{
    u32 addr = 0;
    if (m_started && has_device(this, bus, dev, fn)) {
        addr = config_address(bus, dev, fn, off);
        spin_lock::guard g(&m_lock);
        write_ctl(this, PEXDADRS, addr);
        write_ctl(this, PEXDCMND, 251);
        eieio();
        write_ctl(this, PEXDWDATA, value);
    }
    return addr & 0xFFFFFFFC;
}

u32 pcie_root::read(u64 off, u64 size)
{
    u32 addr = off & 0xFFFFFFFC;
    u8 byte = off & 3;
    u32 enables;
    if (size == 1)
        enables = 1 << byte;
    else {
        enables = 15;
        if (size == 2)
            enables = 3 << byte;
    }
    spin_lock::guard g(&m_lock);
    write_ctl(this, PEXDADRS, addr);
    u32 cmd = ((enables << 4) & 0xFF0) | 2;
    if (!PCIEXC_BIG_ENDIAN(this))
        cmd = swab32(cmd);
    u64 ctl = m_ctl->m_ea;
    *reg32(ctl + PEXDCMND) = cmd;
    eieio();
    eieio();
    u32 v = *reg32(ctl + PEXDRDATA);
    if (!PCIEXC_BIG_ENDIAN(this))
        v = swab32(v);
    v = swab32(v);
    if (size == 1)
        return v >> ((byte * 8) & 0x18);
    if (size == 2) {
        if (byte == 0)
            return v >> 16;
        return v;
    }
    return swab32(v);
}

int pcie_root::map_dma(u64 addr, u64 size, u64 flags, u64 *out)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region **p = m_maps;
    u64 i;
    iosys_reserved_region *r;
    for (i = 0; i < 32; i++) {
        r = *p++;
        if (__builtin_expect(r != 0, 1) && holds(r, addr) && holds(r, addr + size - 1))
            break;
    }
    if (i > 31)
        return -6;
    iosys_mapped_region *m;
    return m_device->map_dma_locked(r, addr - r->m_base, size, out, &m,
                                    0xE000000000000000UL, 0);
}

int pcie_root::map(u64 size, u64 *out, u64 shift)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region **p = m_maps;
    u64 i;
    iosys_reserved_region *r;
    for (i = 0; i < 32; i++) {
        r = *p++;
        if (r == 0)
            break;
    }
    if (i > 31)
        return -2;
    int rc = m_device->reserve_dma_locked(size, &m_maps[i], shift, 0);
    if (rc == 0) {
        *out = m_maps[i]->m_base;
        return 0;
    }
    *out = 0;
    return rc;
}

int pcie_root::check_range(u64 addr, u64 size)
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

void pcie_root::write(u64 off, u64 value, u64 size)
{
    u8 byte = off & 3;
    u32 enables = 1 << byte;
    u32 addr = off & 0xFFFFFFFC;
    if (size != 1) {
        enables = 15;
        if (size == 2)
            enables = 3 << byte;
    }
    u32 data = (u32)value << (byte * 8);
    spin_lock::guard g(&m_lock);
    write_ctl(this, PEXDADRS, addr);
    write_ctl(this, PEXDCMND, ((enables << 4) & 0xFF0) | 3);
    eieio();
    write_ctl(this, PEXDWDATA, data);
}

int pcie_root::io_address(u64 addr, u64 *out)
{
    spin_lock::guard g(&m_lock);
    for (int i = 0; i < 32; i++) {
        if (holds(m_maps[i], addr))
            return m_device->translate(addr, out);
    }
    return -6;
}

int pcie_root::unmap(u64 addr)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region **p = m_maps;
    u64 i;
    iosys_reserved_region *r;
    for (i = 0; i < 32; i++) {
        r = *p++;
        if (r->m_base == addr)
            break;
    }
    if (i > 31)
        return -6;
    int rc = m_device->release_dma_locked(r);
    m_maps[i] = 0;
    return rc;
}

int pcie_root::unmap_dma(u64 addr, u64 size, u64 arg)
{
    spin_lock::guard g(&m_lock);
    u64 i = 0;
    iosys_reserved_region **p;
    iosys_reserved_region *r;
    for (p = m_maps; p != m_maps + 32; p++, i++) {
        r = *p;
        if (holds(r, addr) && holds(r, addr + size - 1))
            break;
    }
    int rc = -6;
    if (i <= 31) {
        iosys_mapped_region *map = r->find_bus(addr);
        m_maps[i]->find_ea(arg);
        if (map != 0)
            rc = m_device->unmap_dma_locked(map);
    }
    return rc;
}
