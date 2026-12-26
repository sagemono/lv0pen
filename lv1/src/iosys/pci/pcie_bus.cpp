#define PCIE_BUS_UNIT
#define PCI_FIND_CAPABILITY_U32
#include "iosys_pci.h"
#include "io_allocater.h"
#include "console.h"

pcie_bus *g_pcie_bus;

pcie_bus *get_pcie_bus()
{
    return g_pcie_bus;
}

u32 pcie_bus::get_irq_pin(u32 bus, u32 dev, u32 fn)
{
    if (m_bus == bus)
        return m_host->read_config(m_bus, dev, fn, 0x3C) & 0xFF00;
    return ((dev & 3) + 1) << 8 & 0xFF00;
}

void pcie_bus::set_payload_sizes()
{
    u32 max = m_root->max_payload();
    for (u64 i = 0; i < m_count; i++) {
        pcie_device *d = m_pcie_devices[i];
        u32 bus = d->m_bus;
        u32 dev = d->m_dev;
        u32 fn = d->m_fn;
        int cap = find_capability(bus, dev, fn, 0x10);
        if (cap == 0)
            continue;
        u32 reg = cap + 8;
        u64 ctl = m_host->read_config(bus, dev, fn, reg);
        u32 payload = (ctl >> 5) & 7;
        u32 read_req = (ctl >> 12) & 7;
        if (max < payload)
            payload = max;
        payload <<= 5;
        if (max < read_req)
            read_req = max;
        read_req <<= 12;
        m_host->write_config(bus, dev, fn, reg, read_req | (payload | (ctl & 0xFFFF8F1F)));
    }
}

void pcie_bus::init()
{
    u32 last;
    scan(m_bus, &last);
    v208();
    set_payload_sizes();
}

pci_device *pcie_bus::create_device(u32 bus, u32 dev, u32 fn, u16 vendor,
                                    u16 device, u32 class_code)
{
    u64 n = m_count;
    if (n > 15)
        return 0;
    pcie_device *d = new (std::nothrow) pcie_device(n, bus, dev, fn, vendor, device,
                                                    class_code, m_host, this);
    if (d == 0)
        return 0;
    u64 i = m_count++;
    m_devices[i] = d;
    m_pcie_devices[i] = d;
    return d;
}

pcie_bus::~pcie_bus()
{
    for (u64 i = 0; i < m_count; i++)
        if (m_pcie_devices[i] != 0)
            delete m_pcie_devices[i];
}

pcie_bus::pcie_bus(u64 a, u64 b) : pci_bus(a, b)
{
    m_root = 0;
    for (int i = 0; i < 16; i++)
        m_pcie_devices[i] = 0;
    m_bus = 1;
    m_io_size = 0x100000000UL;
    m_io_base = 0;
}

static inline void put_location(u64 bus, u64 dev, u64 fn)
{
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

void pcie_bus::scan(u32 bus, u32 *last)
{
    u32 next = bus + 1;
    *last = bus;
    for (u64 dev = 0; dev != 16; dev++) {
        u32 multi = 0;
        for (u64 fn = 0; fn != 4; fn++) {
            u32 id = m_host->read_config(bus, dev, fn, 0);
            u16 vendor = id;
            if (vendor == 0xFFFF)
                break;
            u16 device = id >> 16;
            u32 class_code = m_host->read_config(bus, dev, fn, 8);
            u32 header = m_host->read_config(bus, dev, fn, 12);
            u32 type = header & 0x7F0000;
            if (fn == 0)
                multi = header & 0x800000;
            u32 cap;
            if (type == 0) {
                if (get_pcie_cap(bus, dev, fn, &cap) < 0 || (cap & 0xF00000) == 0
                    || (cap & 0xF00000) == 0x100000) {
                    add_function(bus, dev, fn, vendor, device, class_code);
                } else {
                    console_puts("Unsupported PCI Ex device/port type:0x");
                    g_console.set_base(16);
                    put_long(cap);
                    console_puts("\n");
                }
            } else if (type == 0x10000) {
                if (get_pcie_cap(bus, dev, fn, &cap) < 0) {
                    console_puts("Can't get PCI Express capability. ");
                    put_location(bus, dev, fn);
                    console_puts("Ignore this PCI-PCI Bridge. ");
                    put_location(bus, dev, fn);
                } else {
                    u32 port = cap & 0xF00000;
                    if (port == 0x500000 || port == 0x600000 || port == 0x700000) {
                        *last = 255;
                        u32 primary = bus & 0xFF;
                        u32 secondary = next << 8 & 0xFF00;
                        m_host->write_config(bus, dev, fn, 24,
                                             (0xFF0000 | secondary | primary) & 0xFFFFFF);
                        if (vendor == 0x1033 && device == 0x125) {
                            u64 v = m_host->read_config(bus, dev, fn, 60);
                            m_host->write_config(bus, dev, fn, 60, v | 0x400000);
                            iosys_delay(100);
                            m_host->write_config(bus, dev, fn, 60, v & ~0x400000UL);
                            iosys_delay(200);
                        }
                        u64 io = m_io_base;
                        u64 mem = m_mem_base;
                        u64 mem_left = m_mem_size;
                        u64 io_left = m_io_size;
                        scan(next, last);
                        u32 mem_limit = mem + (mem_left - m_mem_size);
                        m_host->write_config(bus, dev, fn, 32,
                                             ((mem_limit & 0xFFF00000) + ((mem >> 16) & 0xFFF0)) & ~0xF);
                        u32 io_limit = io + (io_left - m_io_size);
                        m_host->write_config(bus, dev, fn, 48,
                                             (io_limit & 0xFFFF0000) + (u16)(io >> 16));
                        m_host->write_config(bus, dev, fn, 28,
                                             ((io_limit & 0xF000) | ((io >> 8) & 0xF0) | 0x101) & 0xF1F1);
                        m_host->write_config(bus, dev, fn, 24,
                                             (secondary | primary | (*last << 16 & 0xFF0000)) & 0xFFFFFF);
                        u32 cmd = m_host->read_config(bus, dev, fn, 4);
                        m_host->write_config(bus, dev, fn, 4, cmd | 7);
                        next = *last + 1;
                    } else {
                        console_puts("Unsupported device/port type:0x");
                        g_console.set_base(16);
                        put_long(header & 0xF00000);
                        console_puts("\n");
                    }
                }
            } else {
                console_puts("Unknown PCI header type(");
                put_long(type);
                console_puts(") ");
                put_location(bus, dev, fn);
            }
            if (multi == 0)
                break;
        }
    }
}

pcie_device::~pcie_device() { }

pcie_device::pcie_device(u64 id, u32 bus, u32 dev, u32 fn, u16 vendor, u16 device,
                         u32 class_code, pci_host *host, pci_bus *pci)
    : pci_device(id, bus, dev, fn, vendor, device, class_code, host, pci)
{
}
