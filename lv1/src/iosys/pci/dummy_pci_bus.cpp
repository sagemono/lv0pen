#define PCI_FIND_CAPABILITY_U32
#include "iosys_ioif.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

dummy_pci_bus *g_dummy_pci_bus;

dummy_pci_bus *get_dummy_pci_bus()
{
    return g_dummy_pci_bus;
}

void dummy_pci_bus::init() { }
void dummy_pci_bus::scan(u32, u32 *) { }
void dummy_pci_bus::scan_listed(u32) { }
int dummy_pci_bus::get_pcie_cap(u32, u32, u32, u32 *) { return -1; }
u32 dummy_pci_bus::find_capability(u32, u32, u32, u32) { return 0; }
void dummy_pci_bus::add_function(u32, u32, u32, u16, u16, u32) { }
u32 dummy_pci_bus::get_irq_pin(u32, u32, u32) { return 0; }
void dummy_pci_bus::assign_memory(u64) { }
void dummy_pci_bus::assign_io(u64) { }
void dummy_pci_bus::v208() { }
int dummy_pci_bus::map_mmio_region(u64, u64, u64, u64 *) { return -20; }
int dummy_pci_bus::unmap_mmio_region(u64, u64) { return -20; }
int dummy_pci_bus::unmap_mmio(u64) { return -20; }
int dummy_pci_bus::allocate_io(u64, u64 *, u64, u64) { return -20; }
int dummy_pci_bus::map_io(u64, u64, u64, u64 *) { return -20; }
int dummy_pci_bus::unmap_io(u64, u64, u64, u64) { return -20; }
int dummy_pci_bus::release_io(u64) { return -20; }
int dummy_pci_bus::translate(u64, u64 *) { return -20; }
int dummy_pci_bus::get_ioid(u64 *) { return -20; }
int dummy_pci_bus::v104(u64, u64, u64, u64, u64) { return -20; }
int dummy_pci_bus::v112(u64, u64, u64, u64, u64) { return -20; }

u32 dummy_pci_bus::read_config(u32 bus, u32 dev, u32 fn, u32 off, u32 size)
{
    if (bus != 0)
        return 0;
    if (dev != 0)
        return 0;
    if (fn != 0)
        return 0;
    if (size != 4)
        return 0;
    if (off == 0)
        return 0x81FF104D;
    if (off == 8)
        return 0xFF000001;
    return 0;
}

void dummy_pci_bus::write_config(u32, u32, u32, u32, u32, u32) { }

int dummy_pci_bus::check_mmio(u64 addr, u64 size)
{
    int rc = -17;
    if (get_dbgcard_bridge() != 0 && addr >= 0x1C000000 && addr + size <= 0x1EFFFFFF)
        rc = 0;
    return rc;
}

int dummy_pci_bus::translate_mmio(u64 addr, u64 *out)
{
    int rc = -17;
    if (get_dbgcard_bridge() != 0 && addr >= 0x1C000000 && addr <= 0x1EFFFFFF) {
        *out = get_ioif()->m_sb_base + addr;
        rc = 0;
    }
    return rc;
}

pci_device *dummy_pci_bus::create_device(u32 bus, u32 dev, u32 fn, u16 vendor,
                                         u16 device, u32 class_code)
{
    u64 n = m_count;
    if (n > 15)
        return 0;
    pci_device *d = new (std::nothrow) pci_device(n, bus, dev, fn, vendor, device, class_code,
                                                  0, this);
    if (d == 0)
        return 0;
    m_devices[m_count++] = d;
    return d;
}

dummy_pci_bus::~dummy_pci_bus()
{
    g_dummy_pci_bus = 0;
}

dummy_pci_bus::dummy_pci_bus() : pci_bus(0, 0)
{
    g_dummy_pci_bus = this;
    if (get_dbgcard_bridge() != 0)
        m_has_dbgcard = true;
}

u8 pci_device::assigned_bars()
{
    u8 n = 0;
    for (int i = 0; i < 6; i++)
        if (m_bars[i].state == 2)
            n++;
    return n;
}

bool pci_device::has_mem_bar(u32 index)
{
    for (int i = 0; i < 6; i++) {
        if (m_bars[i].state == 2 && m_bars[i].index == index && !m_bars[i].io)
            return true;
    }
    return false;
}

int pci_device::get_mem_bar(u32 index, u64 *addr, u64 *size)
{
    for (u32 i = 0; i < 6; i++) {
        if (m_bars[i].state == 2 && m_bars[i].index == index && !m_bars[i].io) {
            *addr = m_bars[i].addr;
            *size = m_bars[i].size;
            return 0;
        }
    }
    return -6;
}

int pci_device::get_io_bar(u32 index, u64 *addr, u64 *size)
{
    for (u32 i = 0; i < 6; i++) {
        if (m_bars[i].state == 2 && m_bars[i].index == index && m_bars[i].io) {
            *addr = m_bars[i].addr;
            *size = m_bars[i].size;
            return 0;
        }
    }
    return -6;
}

int pci_device::in_io_bar(u64 addr)
{
    for (int i = 0; i < 6; i++) {
        if (m_bars[i].state == 2 && m_bars[i].io && m_bars[i].addr <= addr
            && addr < m_bars[i].addr + m_bars[i].size)
            return 1;
    }
    return 0;
}

u8 pci_device::read8(u64 addr) { return m_host->read(addr, 1); }
void pci_device::write8(u64 addr, u64 value) { m_host->write(addr, value, 1); }
u16 pci_device::read16(u64 addr) { return m_host->read(addr, 2); }
void pci_device::write16(u64 addr, u64 value) { m_host->write(addr, value, 2); }
u32 pci_device::read32(u64 addr) { return m_host->read(addr, 4); }
void pci_device::write32(u64 addr, u64 value) { m_host->write(addr, value, 4); }

int pci_device::io_of(u64 bus, u64 *io)
{
    return m_pci_bus->translate_mmio(bus, io);
}

int pci_device::translate(u64 bus, u64 *io)
{
    return m_pci_bus->translate(bus, io);
}

void pci_device::add_io_bar(u8 index, u64 size, u8 is64)
{
    u32 i;
    for (i = 0; i < 6; i++) {
        if (m_bars[i].state == 0)
            break;
    }
    if (i < 6) {
        m_bars[i].state = 1;
        m_bars[i].io = 1;
        m_bars[i].is64 = is64;
        m_bars[i].index = index;
        m_bars[i].size = size;
    }
}

void pci_device::add_mem_bar(u8 index, u64 size, u8 is64)
{
    u32 i;
    for (i = 0; i < 6; i++) {
        if (m_bars[i].state == 0)
            break;
    }
    if (i < 6 && size != 0) {
        m_bars[i].state = 1;
        m_bars[i].io = 0;
        m_bars[i].is64 = is64;
        m_bars[i].index = index;
        m_bars[i].size = size;
    }
}

static inline long bar_cntlzd(u64 v)
{
    long n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(v));
    return n;
}

void pci_device::write_bars()
{
    u32 reg = 0x10;
    pci_bar *b = m_bars;
    for (int i = 0; i < 6; i++, b++) {
        if (b->state != 2)
            continue;
        if (!b->io && b->is64) {
            m_host->write_config(m_bus, m_dev, m_fn, reg, (u32)b->addr & ~0xF);
            reg += 4;
            m_host->write_config(m_bus, m_dev, m_fn, reg, b->addr >> 32);
            reg += 4;
        } else if (b->io) {
            m_host->write_config(m_bus, m_dev, m_fn, reg, (u32)b->addr & ~3);
            reg += 4;
        } else {
            m_host->write_config(m_bus, m_dev, m_fn, reg, (u32)b->addr & ~0xF);
            reg += 4;
        }
    }
    u32 v = m_host->read_config(m_bus, m_dev, m_fn, 0x3C);
    m_host->write_config(m_bus, m_dev, m_fn, 0x3C, (v & 0xFFFFFF00) | m_irq_line);
}

int pci_device::is_disabled()
{
    return (m_host->read_config(m_bus, m_dev, m_fn, 4) & 7) == 0;
}

void pci_device::assign_bars(u64 base, u64 end, int io)
{
    if (!io) {
        m_mem_end = end;
        m_mem_base = base;
    } else {
        m_io_end = end;
        m_io_base = base;
    }
    int bit;
    u64 addr = base;
    int placed = 0;
    for (bit = 0; bit < 64; bit++) {
        if (placed)
            addr = base + (1L << bit);
        for (int i = 0; i < 6; i++) {
            if (m_bars[i].state == 1 && m_bars[i].io == io && m_bars[i].size == (1L << bit)) {
                m_bars[i].addr = addr;
                m_bars[i].state = 2;
                placed = 1;
                addr += m_bars[i].size;
            }
        }
    }
}

int pci_device::map_mmio(u64 addr, u64 size)
{
    return m_pci_bus->check_mmio(addr, size);
}

int pci_device::map_mmio_region(u64 addr, u64 size, u64 flags, u64 *ea)
{
    return m_pci_bus->map_mmio_region(addr, size, flags, ea);
}

int pci_device::unmap_mmio_region(u64 addr, u64 ea)
{
    return m_pci_bus->unmap_mmio_region(addr, ea);
}

int pci_device::unmap_mmio(u64 addr)
{
    return m_pci_bus->unmap_mmio(addr);
}

int pci_device::allocate_io(u64 size, u64 *base, u64 shift, u64 lpar)
{
    int rc = m_pci_bus->allocate_io(size, base, shift, lpar);
    if (rc == 0 && m_io_space == (u64)-1) {
        u64 v;
        rc = m_pci_bus->get_ioid(&v);
        m_io_space = v;
    }
    return rc;
}

int pci_device::map_io(u64 bus, u64 size, u64 shift, u64 flags, u64 *ea)
{
    return m_pci_bus->map_io(bus, size, flags, ea);
}

int pci_device::unmap_io(u64 bus, u64 size, u64 shift, u64 ea, bool flag)
{
    return m_pci_bus->unmap_io(bus, size, ea, flag);
}

int pci_device::release_io(u64 base)
{
    return m_pci_bus->release_io(base);
}

u64 pci_device::bar_window(int io)
{
    u64 n = 0;
    u64 total = 0;
    for (int i = 0; i < 6; i++) {
        if (m_bars[i].state == 1 && m_bars[i].io == io) {
            n++;
            total += m_bars[i].size;
        }
    }
    u64 r = 0;
    if (total != 0) {
        u64 top = total & (1L << (63 - bar_cntlzd(total)));
        r = top;
    }
    if (n != 0)
        r *= 2;
    return r;
}

int pci_device::open(u64 lpar)
{
    spin_lock::guard g(&m_open_lock);
    if (m_open)
        return -9;
    if ((m_forced && !m_allowed) || (!m_forced && m_pci_bus->is_dummy_device(m_vendor, m_device)))
        return -4;
    m_open = true;
    m_owner = lpar;
    pci_bar *b = m_bars;
    for (int i = 0; i < 6; i++, b++) {
        if (b->state == 2 && !b->io)
            add_mmio(b->index, b->addr, b->size);
    }
    return 0;
}

pci_device::pci_device(u64 id, u32 bus, u32 dev, u32 fn, u16 vendor, u16 device,
                       u32 class_code, pci_host *host, pci_bus *pci)
    : iosys_device(id)
{
    m_bus = bus;
    m_dev = dev;
    m_fn = fn;
    m_vendor = vendor;
    m_device = device;
    m_class = class_code;
    *(u32 *)m_148 = 0;
    m_mem_base = 0;
    m_mem_end = 0;
    m_io_base = 0;
    m_io_end = 0;
    m_host = host;
    m_pci_bus = pci;
    m_forced = false;
    m_allowed = false;
    for (int i = 0; i < 6; i++) {
        m_bars[i].state = 0;
        m_bars[i].io = 0;
        m_bars[i].is64 = 0;
        m_bars[i].index = 0;
        m_bars[i].size = 0;
        m_bars[i].addr = 0;
    }
}

u64 pci_device::largest_bar(int io)
{
    u64 total = 0;
    for (int i = 0; i < 6; i++) {
        bool mine = m_bars[i].state == 1 && m_bars[i].io == io;
        bool hit = mine;
        if (hit)
            total += m_bars[i].size;
    }
    if (total != 0)
        return total & (1L << (63 - __builtin_clzl(total)));
    return 0;
}

int pci_device::close(u64 lpar)
{
    int rc;
    spin_lock::guard g(&m_open_lock);
    if (m_open && m_owner == lpar) {
        if (!m_pci_bus->is_dummy_device(m_vendor, m_device)) {
            u32 cmd = m_host->read_config(m_bus, m_dev, m_fn, 4);
            m_host->write_config(m_bus, m_dev, m_fn, 4, cmd & 0xFFFFFEB8);
        }
        unmap_all(m_owner);
        release_all(m_owner);
        unmap_mmio_of(m_owner);
        release_mmio(m_owner);
        rc = 0;
        m_open = false;
        m_owner = -1;
    } else {
        rc = -11;
    }
    return rc;
}

pci_device::~pci_device()
{
    if (m_open)
        close(m_owner);
}
