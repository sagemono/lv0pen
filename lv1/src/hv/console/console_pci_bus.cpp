#define CONSOLE_DEVICE_IMPL
#define PCI_DEVPARAM_MEMBERWISE_COPY
#include "console_devices.h"

extern console_pci_bus *g_console_pci_buses[];

int console_pci_bus::scan()
{
    pci_devparam *rec = new (std::nothrow) pci_devparam;
    pci_bus *bus = ::get_pci_bus();
    u64 n = bus->m_count;
    int i = 0;
    for (u64 k = 0; k < n; k++) {
        i = k;
        pci_device *d = bus->device_at(k);
        if (d == 0)
            break;
        rec->dev = d->m_dev;
        rec->vendor = d->m_vendor;
        rec->device = d->m_device;
        pci_devparam *copy = new (std::nothrow) pci_devparam(*rec);
        m_devices[k] = (pci_device *)copy;
        i = k + 1;
    }
    m_count = i;
    if (rec != 0)
        delete rec;
    return i;
}

static inline bool has_ids(pci_devparam *d, int vendor, int device)
{
    return d->vendor == vendor && d->device == device;
}

int console_pci_bus::count(u16 vendor, u16 device)
{
    int n = 0;
    for (int i = 0; i < m_count; i++) {
        pci_devparam *d = (pci_devparam *)m_devices[i];
        if (has_ids(d, vendor, device))
            n++;
    }
    return n;
}

int console_pci_bus::find(int vendor, int device, int n, pci_device **out)
{
    for (int i = 0; i < 32; i++) {
        pci_devparam *d = (pci_devparam *)m_devices[i];
        if (has_ids(d, vendor, device) && n-- == 0) {
            *out = (pci_device *)d;
            return 0;
        }
    }
    return -10;
}

inline console_pci_bus::console_pci_bus(u64 index)
    : m_count(0), m_index(index)
{
    g_console_pci_buses[index] = this;
    for (int i = 0; i < 32; i++)
        *(&m_devices[1] + i) = 0;
}

console_pci_bus *get_pci_bus(u64 index)
{
    console_pci_bus *b = g_console_pci_buses[index];
    if (b != 0)
        return b;
    b = new (std::nothrow) console_pci_bus(index);
    if (b != 0)
        b->scan();
    return b;
}
