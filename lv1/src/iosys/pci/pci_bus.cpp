#define PCI_FIND_CAPABILITY_U32
#include "iosys_pci.h"
#include "iosys_sb_epcic.h"
#include "console.h"

pci_bus *g_pci_bus;

static u16 g_pci_listed_ids[6] = { 0x104D, 0x81FF, 0x104D, 0x8183, 0x8086, 0x1076 };

pci_bus::pci_bus(u64 a, u64 b)
    : m_host(0), m_count(0), m_mem_size(b), m_mem_base(a), m_io_size(0x10000), m_io_base(4096), m_driver(0),
      m_has_dbgcard(false), m_dbgcard_bus(0), m_dbgcard_dev(0), m_212(0), m_lv2_ether_bus(0), m_lv2_ether_dev(16)
{
    for (int i = 0; i < 16; i++)
        m_devices[i] = 0;
    m_bus = 0;
    g_pci_bus = this;
}

bool pci_bus::any_open()
{
    for (u64 i = 0; i < m_count; i++) {
        pci_device *d = m_devices[i];
        if (d != 0 && (u8)d->is_open() != 0)
            return true;
    }
    return false;
}

__attribute__((used)) inline bool pci_bus::is_listed(u16 vendor, u16 device)
{
    u16 *ids = g_pci_listed_ids;
    return (ids[0] == vendor && ids[1] == device) || (ids[2] == vendor && ids[3] == device)
        || (ids[4] == vendor && ids[5] == device);
}

int pci_bus::get_pcie_cap(u32 bus, u32 dev, u32 fn, u32 *cap)
{
    u32 status = m_host->read_config(bus, dev, fn, 4);
    int rc = -1;
    if (status & 0x100000) {
        u32 off = find_capability(bus, dev, fn, 16);
        rc = -1;
        if (off != 0) {
            *cap = m_host->read_config(bus, dev, fn, off);
            rc = 0;
        }
    }
    return rc;
}

u32 pci_bus::find_capability(u32 bus, u32 dev, u32 fn, u32 id)
{
    u32 p = (u8)m_host->read_config(bus, dev, fn, 52);
    while (p != 0) {
        u32 v = m_host->read_config(bus, dev, fn, p);
        u8 c = v;
        if ((u8)c == (u8)id)
            break;
        p = (u8)(v >> 8);
    }
    return p;
}

bool pci_bus::is_dummy_device(u16 vendor, u16 device)
{
    if (vendor != 0x104D)
        return false;
    if (device != 0x81FF)
        return false;
    return true;
}

bool pci_bus::is_hidden(u16 vendor, u16 device)
{
    if (vendor != 0x8086)
        return false;
    if (device != 0x1076)
        return false;
    return true;
}

void pci_bus::close_all(u64 lpar)
{
    for (u64 i = 0; i < m_count; i++) {
        pci_device *d = m_devices[i];
        if (d != 0)
            d->close(lpar);
    }
}

u32 pci_bus::get_irq_pin(u32 bus, u32 dev, u32 fn)
{
    u32 pin = 0xFFFFFF00;
    if (m_bus != bus)
        pin = ((dev & 3) + 1) << 8;
    return pin & 0xFF00;
}

pci_device *pci_bus::find_device(u32 bus, u32 dev, u32 fn)
{
    for (u64 i = 0; i < m_count; i++) {
        pci_device *d = m_devices[i];
        if (d->m_bus == bus && d->m_dev == dev && d->m_fn == fn)
            return d;
    }
    return 0;
}

pci_device *pci_bus::device_at(u64 index)
{
    if (index < m_count)
        return m_devices[index];
    return 0;
}

int pci_bus::check_mmio(u64 addr, u64 size)
{
    return m_host->check_range(addr, size);
}

int pci_bus::map_mmio_region(u64 addr, u64 size, u64 flags, u64 *ea)
{
    return m_host->translate(addr, size, flags, ea);
}

int pci_bus::unmap_mmio_region(u64 addr, u64 ea)
{
    return m_host->check_address(addr);
}

int pci_bus::unmap_mmio(u64 addr)
{
    return m_host->check_address2(addr);
}

int pci_bus::allocate_io(u64 size, u64 *base, u64 shift, u64 lpar)
{
    return m_host->map(size, base, shift);
}

int pci_bus::map_io(u64 bus, u64 size, u64 flags, u64 *ea)
{
    return m_host->map_dma(bus, size, flags, ea);
}

int pci_bus::unmap_io(u64 bus, u64 size, u64 ea, u64 flag)
{
    return m_host->unmap_dma(bus, size, ea);
}

int pci_bus::release_io(u64 base)
{
    return m_host->unmap(base);
}

int pci_bus::translate(u64 bus, u64 *io)
{
    return m_host->io_address(bus, io);
}

int pci_bus::get_ioid(u64 *out)
{
    return m_host->get_ioid(out);
}

int pci_bus::translate_mmio(u64 addr, u64 *out)
{
    return m_host->translate_mmio(addr, out);
}

int pci_bus::v104(u64 a, u64 b, u64 c, u64 d, u64 e)
{
    return m_host->request_irq((long (*)(void *))b, (void *)c, a, (ioif_irq **)d);
}

int pci_bus::v112(u64 a, u64 b, u64 c, u64 d, u64 e)
{
    return m_host->free_irq((ioif_irq *)a, b);
}

u32 pci_bus::read_config(u32 bus, u32 dev, u32 fn, u32 off, u32 size)
{
    union {
        u32 w;
        u8 b[4];
    } bytes;
    union {
        u32 w;
        u16 h[2];
    } halves;
    u32 w = m_host->read_config(bus, dev, fn, off);
    if (size == 1) {
        bytes.w = w;
        return bytes.b[~off & 3];
    }
    if (size == 2) {
        bool odd = ((u64)off & 3) != 0;
        halves.w = w;
        return halves.h[!odd];
    }
    return w;
}

void pci_bus::write_config(u32 bus, u32 dev, u32 fn, u32 off, u32 size, u32 value)
{
    union {
        u32 w;
        u16 h[2];
        u8 b[4];
    } v;
    if (size == 1) {
        v.w = m_host->read_config(bus, dev, fn, off);
        v.b[~off & 3] = value;
    } else if (size == 2) {
        v.w = m_host->read_config(bus, dev, fn, off);
        v.h[(off & 3) == 0] = value;
    } else
        v.w = value;
    m_host->write_config(bus, dev, fn, off, v.w);
}

pci_bus::~pci_bus()
{
    u64 n = m_count;
    m_count = 0;
    for (u64 i = 0; i != n; i++)
        if (m_devices[i] != 0) {
            delete m_devices[i];
            m_devices[i] = 0;
        }
    g_pci_bus = 0;
}

void pci_bus::v208()
{
    for (u64 i = 0; i < m_count; i++)
        m_devices[i]->write_bars();
}

pci_device *pci_bus::create_device(u32 bus, u32 dev, u32 fn, u16 vendor, u16 device,
                                   u32 class_code)
{
    u64 n = m_count;
    if (n > 15)
        return 0;
    pci_device *d = new (std::nothrow) pci_device(n, bus, dev, fn, vendor, device, class_code,
                                                  m_host, this);
    if (d == 0)
        return 0;
    m_devices[m_count++] = d;
    return d;
}

void pci_bus::init()
{
    ((sb_epcic_driver *)m_driver)->quiesce();
    u32 mem_size = m_mem_size;
    u32 mem_base = m_mem_base;
    scan_listed(m_bus);
    u64 base = m_mem_base;
    u64 half = mem_base + (mem_size >> 1);
    if (base > half)
        ((sb_epcic_driver *)m_driver)->set_windows(mem_size);
    else {
        if (mem_base == base)
            ((sb_epcic_driver *)m_driver)->set_windows(0);
        else
            ((sb_epcic_driver *)m_driver)->set_windows(mem_size >> 1);
        m_mem_base = half;
        m_mem_size = mem_size >> 1;
        u32 last;
        scan(m_bus, &last);
    }
    v208();
    ((sb_epcic_driver *)m_driver)->restart_link();
}

pci_bus *get_pci_bus()
{
    if (get_ioif() != 0 && get_ioif()->is_chip_type4() && get_dbgcard_bridge() != 0)
        return get_dummy_pci_bus();
    return g_pci_bus;
}

bool pci_bus::is_valid_device(u64 id)
{
    for (u64 i = 0; i < m_count; i++) {
        pci_device *d = m_devices[i];
        if (d != 0 && d->m_id == id)
            return d->m_forced;
    }
    return false;
}

iosys_device *pci_bus::find_device(u64 id)
{
    for (u64 i = 0; i < m_count; i++) {
        pci_device *d = m_devices[i];
        if (d != 0 && d->m_id == id)
            return d;
    }
    return 0;
}

void pci_bus::add_function(u32 bus, u32 dev, u32 fn, u16 vendor, u16 device, u32 class_code)
{
    pci_device *d = create_device(bus, dev, fn, vendor, device, class_code);
    u32 pin = get_irq_pin(bus, dev, fn);
    u32 *payload = (u32 *)d->m_148;
    if (pin == 0xFF00)
        *payload = m_host->payload_code(bus, dev);
    else
        *payload = m_host->size_code(pin);
    u8 n = 0;
    for (u64 off = 16; off <= 0x27; off += 4) {
        m_host->write_config(bus, dev, fn, off, 0xFFFFFFFF);
        u32 v = m_host->read_config(bus, dev, fn, off);
        if (v == 0xFFFFFFFF || v == 0)
            continue;
        if (v & 1)
            d->add_io_bar(n, -(v & 0xFFFFFFFC), 0);
        else if ((v & 6) == 4) {
            off += 4;
            m_host->write_config(bus, dev, fn, off, 0xFFFFFFFF);
            u64 hi = m_host->read_config(bus, dev, fn, off);
            u64 size = -((v + (hi << 32)) & ~0xFUL);
            if (size <= 0xFFFFF)
                d->add_mem_bar(n, 0x100000, 1);
            else
                d->add_mem_bar(n, size, 1);
        } else {
            u64 size = (u32)-(v & 0xFFFFFFF0);
            if (size <= 0xFFFFF)
                size = 0x100000;
            d->add_mem_bar(n, size, 0);
        }
        n++;
    }
    if (m_mem_size >= d->bar_window(0) && m_io_size >= d->bar_window(1)) {
        assign_memory(m_count - 1);
        assign_io(m_count - 1);
    }
}

void pci_bus::assign_io(u64 index)
{
    u64 base = m_io_base;
    u64 size = m_devices[index]->bar_window(1);
    u64 align = m_devices[index]->largest_bar(1);
    if (align != 0 && (base & (align - 1)) != 0) {
        u64 aligned = align + (base & -align);
        if (m_io_base + m_io_size <= aligned) {
            console_puts("PCI io shortage\n");
            return;
        }
        m_io_size -= aligned - m_io_base;
        m_io_base = aligned;
    }
    if (size - 1 <= 0xFFE)
        size = 4096;
    m_devices[index]->assign_bars(m_io_base, size, 1);
    m_io_base += size;
    m_io_size -= size;
}

void pci_bus::assign_memory(u64 index)
{
    u64 base = m_mem_base;
    u64 size = m_devices[index]->bar_window(0);
    u64 align = m_devices[index]->largest_bar(0);
    if (align != 0 && (base & (align - 1)) != 0) {
        u64 aligned = align + (base & -align);
        if (m_mem_base + m_mem_size <= aligned) {
            console_puts("PCI memory shortage\n");
            return;
        }
        m_mem_size -= aligned - m_mem_base;
        m_mem_base = aligned;
    }
    if (size - 1 <= 0xFFFFE)
        size = 0x100000;
    m_devices[index]->assign_bars(m_mem_base, m_mem_size, 0);
    m_mem_base += size;
    m_mem_size -= size;
}

u64 pci_bus::config_index(u64 id)
{
    u64 n = 2;
    for (u64 i = 0; i < m_count; i++) {
        pci_device *d = m_devices[i];
        if (d != 0 && d->m_id == id)
            break;
        if (d->m_forced)
            n++;
    }
    return n;
}

void pci_bus::scan_listed(u32 bus)
{
    bool hidden = false;
    for (u32 dev = 0; dev != 16; dev++) {
        u32 multi = 0;
        for (u32 fn = 0; fn != 4; fn++) {
            u32 id = m_host->read_config(bus, dev, fn, 0);
            u16 vendor = id;
            if (vendor == 0xFFFF)
                break;
            u16 device = id >> 16;
            u32 cls = m_host->read_config(bus, dev, fn, 8);
            if (vendor == 0x104D && device == 0x81FF) {
                m_dbgcard_bus = bus;
                m_has_dbgcard = true;
                m_dbgcard_dev = dev;
            }
            if (!is_listed(vendor, device))
                continue;
            if (vendor == 0x8086 && device == 0x1076) {
                if (hidden)
                    continue;
                hidden = true;
                m_lv2_ether_bus = bus;
                m_lv2_ether_dev = dev;
            }
            u32 hdr = m_host->read_config(bus, dev, fn, 12);
            if (fn == 0)
                multi = hdr & 0x800000;
            if ((hdr & 0x7F0000) == 0) {
                u32 cmd = m_host->read_config(bus, dev, fn, 4);
                if (cmd & 0xF)
                    m_host->write_config(bus, dev, fn, 4, cmd & 0xFFFFFEB8);
                add_function(bus, dev, fn, id, device, cls);
                u32 v = m_host->read_config(bus, dev, fn, 12);
                m_host->write_config(bus, dev, fn, 12, v | 0x1000);
            }
            if (multi == 0)
                break;
        }
    }
}

void pci_bus::scan(u32 bus, u32 *last)
{
    u32 next = bus + 1;
    *last = bus;
    for (u32 dev = 0; dev != 16; dev++) {
        u32 multi = 0;
        for (u32 fn = 0; fn != 4; fn++) {
            u32 id = m_host->read_config(bus, dev, fn, 0);
            u16 vendor = id;
            if (vendor == 0xFFFF)
                break;
            u16 device = id >> 16;
            u32 cls = m_host->read_config(bus, dev, fn, 8);
            if (vendor == 0x104D && device == 0x81FF) {
                m_dbgcard_bus = bus;
                m_has_dbgcard = true;
                m_dbgcard_dev = dev;
            }
            if (is_listed(vendor, device)) {
                if (vendor != 0x8086)
                    continue;
                if (device != 0x1076 || (m_lv2_ether_bus == bus && m_lv2_ether_dev == dev))
                    continue;
                console_puts("This second_ether is used by Lv2\n");
            }
            u32 hdr = m_host->read_config(bus, dev, fn, 12);
            u32 type = hdr & 0x7F0000;
            if (fn == 0)
                multi = hdr & 0x800000;
            if (type == 0) {
                if ((m_host->read_config(bus, dev, fn, 4) & 0xF) == 0) {
                    add_function(bus, dev, fn, id, device, cls);
                    u32 v = m_host->read_config(bus, dev, fn, 12);
                    m_host->write_config(bus, dev, fn, 12, v | 0x1000);
                }
            } else if (type == 0x10000) {
                *last = 255;
                m_host->write_config(bus, dev, fn, 24,
                                            (0xFF0000 | ((next << 8) & 0xFF00) | (u8)bus) & 0xFFFFFF);
                u64 io = m_io_base;
                u64 mem = m_mem_base;
                u64 mem_size = m_mem_size;
                u64 io_size = m_io_size;
                scan(next, last);
                u64 mem_end = mem + (mem_size - m_mem_size);
                m_host->write_config(bus, dev, fn, 32,
                                            ((mem_end & 0xFFF00000) + ((mem >> 16) & 0xFFF0))
                                                & 0xFFFFFFF0);
                u64 io_end = io + (io_size - m_io_size);
                m_host->write_config(bus, dev, fn, 48,
                                            (u32)((io_end & 0xFFFF0000) + ((io >> 16) & 0xFFFF)));
                m_host->write_config(bus, dev, fn, 28,
                                            ((io_end & 0xF000) | ((io >> 8) & 0xF0) | 0x101) & 0xF1F1);
                m_host->write_config(bus, dev, fn, 24,
                                            (((u64)*last << 16) & 0xFF0000) | (u8)bus
                                                | ((next << 8) & 0xFF00));
                u32 cmd = m_host->read_config(bus, dev, fn, 4);
                m_host->write_config(bus, dev, fn, 4, cmd | 7);
                next = *last + 1;
            } else {
                console_puts("Unknown PCI header type(");
                put_long(type);
                console_puts(") ");
                console_puts("bus:");
                put_long(bus);
                console_puts(" ");
                console_puts("dev:");
                put_long(dev);
                console_puts(" ");
                console_puts("func:");
                put_long(fn);
                console_puts("\n");
            }
            if (multi == 0)
                break;
        }
    }
}
