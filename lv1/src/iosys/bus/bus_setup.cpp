#define IOSYS_PCIE_ROOT
#include "iosys_sb_epcic.h"
#include "console.h"

pci_bus *get_pci_bus();
bool pci_device_open();

int pcie_bus_destroy(bool force)
{
    int rc;
    pcie_root *root = get_pcie_root();
    pcie_bus *bus;
    if (root == 0 || (bus = get_pcie_bus()) == 0) {
        rc = -6;
    } else if (!force && (rc = -9, pci_device_open())) {
    } else {
        g_pcie_bus = 0;
        delete bus;
        root->stop();
        rc = 0;
    }
    return rc;
}

int pcie_bus_create()
{
    int rc;
    ioif *io = get_ioif();
    if (io == 0)
        goto no_device;
    {
        ioif_device *dev = io->device(5);
        bool none = dev == 0;
        bool missing = none;
        if (missing)
            goto no_device;
        pcie_root *root = get_pcie_root();
        if (root == 0) {
            root = new (std::nothrow) pcie_root(dev, io);
            if (root == 0 || root->init() != 0)
                goto no_memory;
        }
        rc = root->start();
        if (rc != 0) {
            if (__builtin_expect(rc != -11, 1))
                rc = -32768;
            goto out;
        }
        u64 base, size;
        dev->region_base(2, &base);
        dev->region_size(2, &size);
        pcie_bus *bus = new (std::nothrow) pcie_bus(base, size);
        if (bus == 0)
            goto no_memory;
        bus->m_host = root;
        bus->m_root = root;
        g_pcie_bus = bus;
        bus->init();
        goto out;
    }
no_memory:
    rc = -2;
    goto out;
no_device:
    rc = -6;
out:
    return rc;
}

int pci_bus_destroy(bool force)
{
    int rc;
    sb_epcic_driver *drv = get_sb_epcic_driver();
    pci_bus *bus;
    if (drv == 0 || (bus = get_pci_bus()) == 0) {
        rc = -6;
    } else if (!force && (rc = -9, pci_device_open())) {
    } else {
        delete bus;
        drv->stop();
        rc = 0;
    }
    return rc;
}

int pci_bus_create()
{
    int rc;
    ioif *io = get_ioif();
    if (io == 0)
        goto no_device;
    if (io->is_chip_type4() && get_dbgcard_bridge() != 0) {
        rc = 0;
        new (std::nothrow) dummy_pci_bus();
        goto out;
    }
    {
        ioif_device *dev = io->device(6);
        if (dev == 0)
            goto no_device;
        sb_epcic_driver *drv = get_sb_epcic_driver();
        if (drv != 0) {
            rc = drv->start();
            if (rc != 0)
                goto out;
        } else {
            drv = new (std::nothrow) sb_epcic_driver(dev, io);
            if (drv == 0)
                goto no_memory;
            rc = drv->initialize();
            if (rc != 0) {
                if (rc == -16)
                    console_puts("skip 2nd initialization step\n");
                goto out;
            }
        }
        u64 base, size;
        dev->region_base(2, &base);
        dev->region_size(2, &size);
        pci_bus *bus = new (std::nothrow) pci_bus(base, size);
        if (bus == 0)
            goto no_memory;
        rc = 0;
        bus->m_host = drv;
        bus->m_driver = (u64)drv;
        bus->init();
        goto out;
    }
no_memory:
    rc = -2;
    goto out;
no_device:
    rc = -6;
out:
    return rc;
}
