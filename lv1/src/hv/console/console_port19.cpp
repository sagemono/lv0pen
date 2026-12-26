#define CONSOLE_DEVICE_IMPL
#include "console_devices.h"
#include "gbe_work.h"

class dbgcard_console_port : public console_port {
public:
    dbgcard_console_port(u64 index, u64 unused, u64 bus);
};

dbgcard_console_port::dbgcard_console_port(u64 index, u64 unused, u64 bus) : console_port(index)
{
    pci_device *dev = 0;
    if (!get_ioif()->is_chip_type4()) {
        gbe_work *w = new (std::nothrow) gbe_work;
        if (w == 0)
            abend_memory_shortage();
        w->init(17);
        console_pci_bus *b = get_pci_bus(bus);
        if (b == 0)
            abend_memory_shortage();
        if (b->find(DBGCARD_VENDOR, DBGCARD_DEVICE, 0, &dev) != 0)
            return;
    }
    dbgcard_device *d = new (std::nothrow) dbgcard_device(this, 0, dev, bus, 0);
    if (d == 0) {
        m_device = 0;
        abend_memory_shortage();
    }
    m_device = d;
    if (d->init() == 0) {
        m_open = true;
        m_ready = true;
    }
}

int console_port19_init(int bus)
{
    if (g_hypervisor_console_request != 23)
        return 0;
    if (!get_ioif()->is_chip_type4()) {
        console_pci_bus *b = get_pci_bus(bus);
        if (b == 0 || b->count(DBGCARD_VENDOR, DBGCARD_DEVICE) <= 0)
            return 0;
    }
    dbgcard_console_port *p = new (std::nothrow) dbgcard_console_port(19, 0, bus);
    copy_console_port(19, 0);
    g_hypervisor_console_request = 19;
    g_hypervisor_console = 19;
    g_console_packet_size = 4096;
    p->request(4096);
    return 1;
}
