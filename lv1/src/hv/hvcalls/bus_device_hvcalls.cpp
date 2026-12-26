#include "hvcall.h"
#include "section.h"
#include "event_port.h"
#include "hvcall_record.h"

#define LV1_ILLEGAL_PARAMETER_AT(n)  LV1_STATUS(1UL << (n), -17)

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

u64 bus_open_device(u64 lpar, u64 bus, u64 dev, u64 flags);
u64 bus_disconnect_irq(u64 lpar, u64 bus, u64 dev, u64 port, u64 irq);
u64 bus_connect_irq(u64 lpar, u64 bus, u64 dev, u64 port, u64 irq);
u64 bus_write_pci_io(u64 lpar, u64 bus, u64 addr, u64 size, u64 width, u64 value);
u64 bus_read_pci_io(u64 lpar, u64 bus, u64 addr, u64 size, u64 width, u64 *value);
u64 bus_write_pci_config(u64 lpar, u64 bus, u64 pci_bus, u64 pci_dev, u64 pci_func,
                         u64 offset, u64 size, u64 value);
u64 bus_read_pci_config(u64 lpar, u64 bus, u64 pci_bus, u64 pci_dev, u64 pci_func,
                        u64 offset, u64 size, u64 *value);
u64 bus_unmap_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 dma_addr, u64 size);
u64 bus_map_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 lpar_addr, u64 dma_addr,
                              u64 size, u64 flags);
u64 bus_free_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 dma_region);
u64 bus_allocate_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 io_size, u64 io_page_size,
                                   u64 flags, u64 *dma_region);
u64 bus_unmap_device_mmio_region(u64 lpar, u64 bus, u64 dev, u64 lpar_addr);
u64 bus_map_device_mmio_region(u64 lpar, u64 bus, u64 dev, u64 bus_addr, u64 size,
                               u64 page_size, u64 *lpar_addr);
u64 bus_close_device(u64 lpar, u64 bus, u64 dev);

static const u64 LAST_BUS = 4;

static inline bool pci_size_ok(u64 size)
{
    return size - 1 <= 1 || size == 4;
}

u64 lv1_open_device(u64 bus, u64 dev, u64 flags)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    return bus_open_device(t_partition->m_entry.m_id, bus, dev, flags);
}

u64 lv1_disconnect_interrupt_event_receive_port(u64 bus, u64 dev, u64 port, u64 irq)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    return bus_disconnect_irq(t_partition->m_entry.m_id, bus, dev, port, irq);
}

u64 lv1_connect_interrupt_event_receive_port(u64 bus, u64 dev, u64 port, u64 irq)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    return bus_connect_irq(t_partition->m_entry.m_id, bus, dev, port, irq);
}

u64 lv1_write_pci_io(u64 bus, u64 addr, u64 size, u64 width, u64 value)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    if (!pci_size_ok(width))
        return LV1_ILLEGAL_PARAMETER_AT(3);
    return bus_write_pci_io(t_partition->m_entry.m_id, bus, addr, size, width, value);
}

u64 lv1_read_pci_io(u64 bus, u64 addr, u64 size, u64 width)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    if (!pci_size_ok(width))
        return LV1_ILLEGAL_PARAMETER_AT(3);
    lpar *p = t_partition;
    t_hv_thread.out[0] = 0;
    u64 lpar = p->m_entry.m_id;
    return bus_read_pci_io(lpar, bus, addr, size, width, &t_hv_thread.out[0]);
}

u64 lv1_write_pci_config(u64 bus, u64 pci_bus, u64 pci_dev, u64 pci_func, u64 offset,
                         u64 size, u64 value)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    if (__builtin_expect(pci_bus > 0xff, 0))
        return LV1_ILLEGAL_PARAMETER_AT(1);
    if (__builtin_expect(pci_dev > 0xff, 0))
        return LV1_ILLEGAL_PARAMETER_AT(2);
    if (__builtin_expect(pci_func > 0xff, 0))
        return LV1_ILLEGAL_PARAMETER_AT(3);
    if (bus == 3) {
        if (__builtin_expect(offset > 0xfff, 0))
            return LV1_ILLEGAL_PARAMETER_AT(4);
    } else {
        if (__builtin_expect(offset > 0xff, 0))
            return LV1_ILLEGAL_PARAMETER_AT(4);
    }
    if (!pci_size_ok(size))
        return LV1_ILLEGAL_PARAMETER_AT(5);
    return bus_write_pci_config(t_partition->m_entry.m_id, bus, pci_bus, pci_dev, pci_func,
                                offset, size, value);
}

u64 lv1_read_pci_config(u64 bus, u64 pci_bus, u64 pci_dev, u64 pci_func, u64 offset,
                        u64 size)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    if (__builtin_expect(pci_bus > 0xff, 0))
        return LV1_ILLEGAL_PARAMETER_AT(1);
    if (__builtin_expect(pci_dev > 0xff, 0))
        return LV1_ILLEGAL_PARAMETER_AT(2);
    if (__builtin_expect(pci_func > 0xff, 0))
        return LV1_ILLEGAL_PARAMETER_AT(3);
    if (bus == 3) {
        if (__builtin_expect(offset > 0xfff, 0))
            return LV1_ILLEGAL_PARAMETER_AT(4);
    } else {
        if (__builtin_expect(offset > 0xff, 0))
            return LV1_ILLEGAL_PARAMETER_AT(4);
    }
    if (!pci_size_ok(size))
        return LV1_ILLEGAL_PARAMETER_AT(5);
    lpar *p = t_partition;
    t_hv_thread.out[0] = 0;
    u64 lpar = p->m_entry.m_id;
    return bus_read_pci_config(lpar, bus, pci_bus, pci_dev, pci_func, offset, size,
                               &t_hv_thread.out[0]);
}

u64 lv1_unmap_device_dma_region(u64 bus, u64 dev, u64 dma_addr, u64 size)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    return bus_unmap_device_dma_region(t_partition->m_entry.m_id, bus, dev, dma_addr, size);
}

u64 lv1_map_device_dma_region(u64 bus, u64 dev, u64 lpar_addr, u64 dma_addr, u64 size,
                              u64 flags)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    if ((flags & ~0xF800000000000800UL) != 0)
        return LV1_ILLEGAL_PARAMETER_AT(5);
    return bus_map_device_dma_region(t_partition->m_entry.m_id, bus, dev, lpar_addr, dma_addr,
                                     size, flags);
}

u64 lv1_free_device_dma_region(u64 bus, u64 dev, u64 dma_region)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    return bus_free_device_dma_region(t_partition->m_entry.m_id, bus, dev, dma_region);
}

u64 lv1_allocate_device_dma_region(u64 bus, u64 dev, u64 io_size, u64 io_page_size,
                                   u64 flags)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    if (__builtin_expect(flags > 3, 0))
        return LV1_ILLEGAL_PARAMETER_AT(4);
    lpar *p = t_partition;
    t_hv_thread.out[0] = 0;
    u64 lpar = p->m_entry.m_id;
    return bus_allocate_device_dma_region(lpar, bus, dev, io_size, io_page_size, flags,
                                          &t_hv_thread.out[0]);
}

u64 lv1_unmap_device_mmio_region(u64 bus, u64 dev, u64 lpar_addr)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    return bus_unmap_device_mmio_region(t_partition->m_entry.m_id, bus, dev, lpar_addr);
}

u64 lv1_map_device_mmio_region(u64 bus, u64 dev, u64 bus_addr, u64 size, u64 page_size)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    lpar *p = t_partition;
    t_hv_thread.out[0] = 0;
    u64 lpar = p->m_entry.m_id;
    return bus_map_device_mmio_region(lpar, bus, dev, bus_addr, size, page_size,
                                      &t_hv_thread.out[0]);
}

u64 lv1_close_device(u64 bus, u64 dev)
{
    hvcall_gate gate;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    return bus_close_device(t_partition->m_entry.m_id, bus, dev);
}

HVCALL_RECORD(g_hvcall_170, 170, lv1_open_device);
HVCALL_RECORD(g_hvcall_171, 171, lv1_close_device);
HVCALL_RECORD(g_hvcall_172, 172, lv1_map_device_mmio_region);
HVCALL_RECORD(g_hvcall_173, 173, lv1_unmap_device_mmio_region);
HVCALL_RECORD(g_hvcall_174, 174, lv1_allocate_device_dma_region);
HVCALL_RECORD(g_hvcall_175, 175, lv1_free_device_dma_region);
HVCALL_RECORD(g_hvcall_176, 176, lv1_map_device_dma_region);
HVCALL_RECORD(g_hvcall_177, 177, lv1_unmap_device_dma_region);
HVCALL_RECORD(g_hvcall_178, 178, lv1_read_pci_config);
HVCALL_RECORD(g_hvcall_179, 179, lv1_write_pci_config);
HVCALL_RECORD(g_hvcall_180, 180, lv1_read_pci_io);
HVCALL_RECORD(g_hvcall_181, 181, lv1_write_pci_io);
HVCALL_RECORD(g_hvcall_197, 197, lv1_connect_interrupt_event_receive_port);
HVCALL_RECORD(g_hvcall_198, 198, lv1_disconnect_interrupt_event_receive_port);
