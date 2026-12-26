#include "iosys_sb_epcic.h"
#include "hvcall.h"
#include "net_port.h"
#include "gelic.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

iosys_device *get_sb_device(u64 bus, u64 dev)
{
    if (bus != 1)
        return 0;
    ioif *io = get_ioif();
    if (io == 0)
        return 0;
    u8 index;
    if (dev == 0)
        index = 0;
    else if (dev == 1)
        index = 3;
    else if (dev == 2)
        index = 4;
    else if (dev == 3) {
        sb_bridge *p = get_ioif()->m_bridge;
        index = 14;
        if (p != 0 && p->present())
            index = 13;
    } else
        index = 14;
    return io->device(index & 0xF);
}

int pci_bus_destroy(bool force);
int pcie_bus_destroy(bool force);
int pci_bus_create();
int pcie_bus_create();
void pcie_bus_changed();
void pci_bus_changed();
pci_bus *get_pci_bus();

long bus_destroy(u64 lpar, u64 bus, u64 force)
{
    bool f = force != 0;
    long rc = -6;
    if (__builtin_expect(bus == 2, 0)) {
        rc = pci_bus_destroy(f);
        if (rc == 0)
            pci_bus_changed();
    } else if (bus == 3) {
        rc = pcie_bus_destroy(f);
        if (rc == 0)
            pcie_bus_changed();
    }
    return rc;
}

long bus_create(u64 lpar, u64 bus)
{
    long rc = -6;
    if (__builtin_expect(bus == 2, 0)) {
        rc = pci_bus_create();
        if (rc == 0)
            pci_bus_changed();
    } else if (bus == 3) {
        rc = pcie_bus_create();
        if (rc == 0)
            pcie_bus_changed();
    }
    return rc;
}

static inline u64 status_at(u32 rc, u32 where)
{
    u64 st = rc;
    if (where != 0)
        st |= 1UL << (where + 31);
    return st;
}

static inline pci_bus *pci_bus_of(u64 bus)
{
    if (__builtin_expect(bus == 2, 0))
        return get_pci_bus();
    if (bus == 3)
        return get_pcie_bus();
    return 0;
}

u64 bus_write_pci_config(u64 lpar, u64 bus, u64 pci_bus_no, u64 pci_dev, u64 pci_fn,
                         u64 offset, u64 size, u64 value)
{
    pci_bus *b;
    if (bus - 1 <= 1) {
        if (bus - 2 > 1)
            return LV1_STATUS(1, -5);
        b = get_pci_bus();
    } else if (bus == 4) {
        return LV1_STATUS(1, -5);
    } else if (bus == 3) {
        b = get_pcie_bus();
    } else
        return LV1_STATUS(1, -6);
    if (b == 0)
        return LV1_STATUS(1, -6);
    if (size == 2) {
        if (offset & 1)
            return LV1_STATUS(0x20, -17);
    } else if (size == 4 && (offset & 3))
        return LV1_STATUS(0x20, -17);
    if (offset - 16 <= 0x2F)
        return LV1_STATUS(0x10, -5);
    if (b->find_device(pci_bus_no, pci_dev, pci_fn) == 0)
        return LV1_STATUS(0, -6);
    b->write_config(pci_bus_no, pci_dev, pci_fn, offset, size, value);
    return 0;
}

u64 bus_read_pci_config(u64 lpar, u64 bus, u64 pci_bus_no, u64 pci_dev, u64 pci_fn,
                        u64 offset, u64 size, u64 *value)
{
    if (bus - 1 <= 1) {
        if (bus - 2 > 1)
            return LV1_STATUS(1, -5);
    } else if (__builtin_expect(bus == 4, 0))
        return LV1_STATUS(1, -5);
    pci_bus *b = pci_bus_of(bus);
    if (b == 0)
        return LV1_STATUS(1, -6);
    if (size == 2) {
        if (offset & 1)
            return LV1_STATUS(0x20, -17);
    } else if (size == 4 && (offset & 3))
        return LV1_STATUS(0x20, -17);
    u32 pb = pci_bus_no;
    u32 pd = pci_dev;
    u32 pf = pci_fn;
    if (b->find_device(pb, pd, pf) == 0) {
        *value = -1;
        return LV1_STATUS(0, -6);
    }
    *value = b->read_config(pb, pd, pf, offset, size);
    return 0;
}

struct bus4_table {
    char pad[0xEE8];
    iosys_device *m_devices[7];
};
extern bus4_table *g_bus4;

long bus_check_device(u64 lpar, u64 bus, u64 dev, u32 *where)
{
    iosys_device *d;
    if (bus - 1 <= 1) {
        *where = 0;
        if (bus == 1) {
            d = get_sb_device(1, dev);
            if (d == 0)
                goto none;
            goto found;
        }
    } else {
        if (bus != 4 && bus != 3) {
            *where = 1;
            return -6;
        }
        *where = 0;
    }
    if (bus == 4) {
        iosys_device *t = (iosys_device *)g_bus4;
        if (dev > 6) {
            if (dev != (u64)-1)
                goto none;
        } else
            t = g_bus4->m_devices[dev];
        if (t == 0)
            goto none;
        if (!t->is_owner(lpar))
            return -11;
        return 0;
    } else {
        pci_bus *b;
        if (bus == 2)
            b = get_pci_bus();
        else if (bus == 3)
            b = get_pcie_bus();
        else
            goto none;
        if (b == 0)
            goto none;
        d = b->find_device(dev);
        if (d == 0)
            goto none;
    }
found:
    if (!d->is_open())
        return -11;
    if (!d->is_owner(lpar))
        return -11;
    return 0;
none:
    *where = 2;
    return -6;
}

static inline iosys_device *bus4_device(u64 dev)
{
    bus4_table *t = g_bus4;
    if (dev <= 6)
        return t->m_devices[dev];
    if (dev == (u64)-1)
        return (iosys_device *)t;
    return 0;
}

iosys_device *bus_find_device(u64 bus, u64 dev)
{
    if (bus == 1)
        return get_sb_device(1, dev);
    if (bus == 4)
        return bus4_device(dev);
    pci_bus *b;
    if (bus == 2)
        b = get_pci_bus();
    else if (bus == 3)
        b = get_pcie_bus();
    else
        return 0;
    if (b == 0)
        return 0;
    return b->find_device(dev);
}

int bus4_disconnect_irq(iosys_device *d, u64 port);
int bus4_connect_irq(iosys_device *d, u64 port);
long pci_disconnect_irq(u64 lpar, u64 dev, u64 port, u64 irq);
int pci_connect_irq(u64 lpar, u64 dev, u64 port, u64 irq);

u64 bus_disconnect_irq(u64 lpar, u64 bus, u64 dev, u64 port, u64 irq)
{
    u32 where = 0;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    if (bus_find_device(bus, dev) == 0)
        return -6;
    if (bus == 1) {
        if (dev == 0) {
            if (irq != 0)
                return LV1_STATUS(8, -6);
            u64 r;
            net_manager *c = g_net_state;
            spin_lock::lock g(&c->m_lock);
            if (c->m_port->m_state == 2) {
                int rc = g_gelic_irq->disconnect((u64)c->m_port, port);
                if (rc == -6)
                    r = LV1_STATUS(4, -6);
                else
                    r = (u32)rc;
            } else
                r = (u32)-6;
            return r;
        }
    } else if (bus == 4) {
        if (irq != 0)
            return LV1_STATUS(8, -6);
        int r = bus4_disconnect_irq(bus4_device(dev), port);
        if (r != -6)
            return (u32)r;
        return LV1_STATUS(4, -6);
    }
    if (!get_pci_bus()->is_valid_device(dev) || irq > 2)
        return LV1_STATUS(8, -6);
    if (port == 0)
        return LV1_STATUS(4, -6);
    long r = pci_disconnect_irq(lpar, dev, port, irq);
    if (r != 0)
        return (u32)r;
    return 0;
}

u64 bus_connect_irq(u64 lpar, u64 bus, u64 dev, u64 port, u64 irq)
{
    u32 where = 0;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    if (bus_find_device(bus, dev) == 0)
        return LV1_STATUS(2, -6);
    if (bus == 1) {
        if (dev == 0) {
            if (irq != 0)
                return LV1_STATUS(8, -6);
            int rc;
            u64 r = -6;
            net_manager *c = g_net_state;
            spin_lock::lock g(&c->m_lock);
            if (c->m_port->m_state == 2) {
                rc = g_gelic_irq->connect((u64)c->m_port, port);
                if (rc == -6)
                    r = LV1_STATUS(4, -6);
                else if (rc == -9)
                    r = LV1_STATUS(8, -9);
                else
                    r = (u32)rc;
            }
            return r;
        }
    } else if (bus == 4) {
        if (irq != 0)
            return LV1_STATUS(8, -6);
        int r = bus4_connect_irq(bus4_device(dev), port);
        if (r == -6)
            return LV1_STATUS(4, -6);
        if (r == -9)
            return LV1_STATUS(8, -9);
        return (u32)r;
    }
    if (!get_pci_bus()->is_valid_device(dev) || irq > 2)
        return LV1_STATUS(8, -6);
    if (port == 0)
        return LV1_STATUS(4, -6);
    u32 r = pci_connect_irq(lpar, dev, port, irq);
    if (r == 0)
        return 0;
    if (r == (u32)-6)
        return LV1_STATUS(4, -6);
    if (r == (u32)-14)
        return LV1_STATUS(8, -9);
    return r | LV1_STATUS(4, 0);
}

u64 bus_unmap_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 dma_addr, u64 size)
{
    u32 where = 0;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return -6;
    int r = d->unmap_dma_range(lpar, dma_addr, size, &where);
    if (r != 0)
        return status_at(r, where);
    return 0;
}

u64 bus_map_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 lpar_addr, u64 dma_addr,
                              u64 size, u64 flags)
{
    u32 where = 0;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return -6;
    int r = d->map_dma_at_locked(lpar, dma_addr, lpar_addr, size, flags, &where);
    if (r != 0)
        return status_at(r, where);
    return 0;
}

u64 bus_free_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 dma_region)
{
    u32 where = 0;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return -6;
    if (bus == 1) {
        if (dev == 1) {
            int r = get_sb_dma_device(0)->free_dma(lpar, dma_region, &where);
            if (r == 0)
                return 0;
            return status_at(r, where);
        } else if (dev == 2) {
            int r = get_sb_dma_device(1)->free_dma(lpar, dma_region, &where);
            if (r == 0)
                return 0;
            return status_at(r, where);
        }
    }
    int r = d->release_dma_at(lpar, dma_region, &where);
    if (r == 0)
        return 0;
    return status_at(r, where);
}

u64 bus_allocate_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 io_size, u64 io_page_size,
                                   u64 flags, u64 *dma_region)
{
    u32 where = 0;
    u64 region;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return -6;
    if (bus == 1 && dev == 1) {
        int r = get_sb_dma_device(0)->allocate_dma(lpar, io_size, io_page_size, flags, &region, &where);
        if (r != 0)
            return status_at(r, where);
    } else if (bus == 1 && dev == 2) {
        int r = get_sb_dma_device(1)->allocate_dma(lpar, io_size, io_page_size, flags, &region, &where);
        if (r != 0)
            return status_at(r, where);
    } else {
        if (flags != 0)
            return LV1_STATUS(0x10, -15);
        int r = d->reserve_dma_checked(lpar, io_size, io_page_size, &region, &where);
        if (r != 0)
            return status_at(r, where);
    }
    *dma_region = region;
    return 0;
}

u64 bus_unmap_device_mmio_region(u64 lpar, u64 bus, u64 dev, u64 lpar_addr)
{
    u32 where = 0;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    if (bus == 1 && dev == 0)
        return LV1_STATUS(4, -17);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return -6;
    int r = d->unmap_mmio_to(lpar, lpar_addr, &where);
    if (r == 0)
        return 0;
    return status_at(r, where);
}

u64 bus_map_device_mmio_region(u64 lpar, u64 bus, u64 dev, u64 bus_addr, u64 size,
                               u64 page_size, u64 *lpar_addr)
{
    u32 where = 0;
    u64 io;
    u64 addr;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    if (bus == 1 && dev == 0)
        return LV1_STATUS(4, -17);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return -6;
    int r = d->map_mmio_to(lpar, bus_addr, size, page_size, &io, &addr, &where);
    if (r != 0)
        return status_at(r, where);
    *lpar_addr = addr;
    return 0;
}

u64 bus_close_device(u64 lpar, u64 bus, u64 dev)
{
    u32 where = 0;
    long rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return -6;
    if (bus == 1) {
        if (dev == 0) {
            net_manager *c = g_net_state;
            spin_lock::lock g(&c->m_lock);
            int r = c->close_port(c->m_port, 0);
            u64 st = (u32)r;
            if (r == 0) {
                int r2 = d->close(lpar);
                st = 0;
                if (r2 != 0)
                    st = (u32)r2;
            }
            return st;
        }
        if (dev == 1)
            return (u32)get_sb_dma_device(0)->close(lpar);
        if (dev == 2)
            return (u32)get_sb_dma_device(1)->close(lpar);
    }
    return (u32)d->close(lpar);
}

u64 bus_open_device(u64 lpar, u64 bus, u64 dev, u64 flags)
{
    if (bus - 1 > 1 && bus != 4 && bus != 3)
        return LV1_STATUS(1, -6);
    iosys_device *d = bus_find_device(bus, dev);
    if (d == 0)
        return LV1_STATUS(2, -6);
    if (bus == 1) {
        if (dev == 0) {
            net_manager *c = g_net_state;
            spin_lock::lock g(&c->m_lock);
            int r = d->reopen(lpar, flags);
            u64 st = (u32)r;
            if (r == 0) {
                int r2 = c->open_port(c->m_port, 0);
                st = 0;
                if (r2 != 0) {
                    d->close(lpar);
                    st = (u32)r2;
                }
            }
            return st;
        }
        if (dev == 1)
            return (u32)get_sb_dma_device(0)->open(lpar);
        if (dev == 2)
            return (u32)get_sb_dma_device(1)->open(lpar);
    }
    return (u32)d->reopen(lpar, flags);
}

u64 bus_write_pci_io(u64 lpar, u64 bus, u64 dev, u64 addr, u64 size, u64 value)
{
    u32 where = 0;
    int rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    pci_bus *b;
    if (bus == 2)
        b = get_pci_bus();
    else if (bus == 3)
        b = get_pcie_bus();
    else
        return LV1_STATUS(2, -6);
    if (b == 0)
        return LV1_STATUS(2, -6);
    pci_device *d = (pci_device *)b->find_device(dev);
    if (d == 0)
        return LV1_STATUS(2, -6);
    if (!(u8)d->in_io_bar(addr))
        return LV1_STATUS(4, -17);
    switch (size) {
    case 1:
        d->write8(addr, (u8)value);
        return 0;
    case 2:
        d->write16(addr, (u16)value);
        return 0;
    case 4:
        d->write32(addr, (u32)value);
        return 0;
    }
    return LV1_STATUS(8, -17);
}

u64 bus_read_pci_io(u64 lpar, u64 bus, u64 dev, u64 addr, u64 size, u64 *value)
{
    u32 where = 0;
    int rc = bus_check_device(lpar, bus, dev, &where);
    if (rc != 0)
        return status_at(rc, where);
    pci_bus *b;
    if (bus == 2)
        b = get_pci_bus();
    else if (bus == 3)
        b = get_pcie_bus();
    else
        return LV1_STATUS(2, -6);
    if (b == 0)
        return LV1_STATUS(2, -6);
    pci_device *d = (pci_device *)b->find_device(dev);
    if (d == 0)
        return LV1_STATUS(2, -6);
    if (!(u8)d->in_io_bar(addr))
        return LV1_STATUS(4, -17);
    switch (size) {
    case 1:
        *value = d->read8(addr);
        return 0;
    case 2:
        *value = d->read16(addr);
        return 0;
    case 4:
        *value = d->read32(addr);
        return 0;
    }
    return LV1_STATUS(8, -17);
}
