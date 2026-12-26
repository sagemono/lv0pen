#ifndef LV1_IOSYS_IOIF_H
#define LV1_IOSYS_IOIF_H

#include "iosys_pci.h"
#include "io_allocater.h"

class ioif;
class io_irq_table;
class stockpile;
class sb_bridge;
class sb_core;

class ioif_component {
public:
    virtual ~ioif_component();
};
class ioif_extension {
public:
    void release();
};

class ioif_irq {
public:
    long (*m_fn)(void *arg);
    void *m_arg;
    int m_irq;
    io_irq_table *m_table;

    ioif_irq(long (*fn)(void *), void *arg, int irq);
    virtual ~ioif_irq();

    void on_interrupt(void *source, bool *unmask);
    void on_interrupt_acked(void *source, bool *unmask);
};

void dump_interrupts(long irq);

class ioif_device : public iosys_device {
public:
    u32 m_slot;
    ioif *m_ioif;
    ioif_irq *m_irq;
    u64 m_ctl;
    u32 m_kind;
    u64 m_window;
    u64 m_window_offset;

    ioif_device(u32 slot, u64 unused, u32 kind, ioif *io);
    virtual ~ioif_device();
    virtual int map_mmio(u64 addr, u64 size);
    virtual int map_mmio_region(u64 addr, u64 size, u64 flags, u64 *ea);
    virtual int unmap_mmio_region(u64 addr, u64 ea);
    virtual int unmap_mmio(u64 addr);
    virtual int allocate_io(u64 size, u64 *base, u64 shift, u64 lpar);
    virtual int map_io(u64 bus, u64 size, u64 shift, u64 flags, u64 *ea);
    virtual int unmap_io(u64 bus, u64 size, u64 shift, u64 ea, bool flag);
    virtual int release_io(u64 base);
    virtual int translate(u64 bus, u64 *io);
    virtual int io_of(u64 bus, u64 *io);

    void region_base(int index, u64 *out);
    void region_size(int index, u64 *out);
    void window_size(u64 *out);
    void dma_window_size(u64 *out);
    int get_ioid(u64 *out);
    int free_irq(ioif_irq *irq, u64 n);
    int bus_address(u64 io, u64 *out);
    u32 address_bits(u64 size);
    void recover_master_error();
    int request_irq(long (*fn)(void *), void *arg, u64 irq, ioif_irq **out);
    void add_region(u64 index, u64 addr, u64 size);
    int clear_error();
    int set_window(u64 io);
    int enable(bool on);
};

class ioif {
public:
    bool m_initialized;
    u64 m_sb_base;
    union {
        u32 m_chip_word;
        u8 m_chip_byte[4];
    };
    u32 m_chip_word2;
    ioif_device *m_devices[16];
    sb_bridge *m_bridge;
    sb_core *m_core;
    ioif_component *m_176;
    ioif_extension *m_184;
    io_allocater *m_internal[17];
    io_allocater *m_external[17];
    bool m_large_pciex;
    u32 m_468;
    stockpile *m_pool;
    u64 m_dthread_base;

    ioif();
    virtual ~ioif();

    u32 chip_id_word();
    bool is_chip_type1();
    bool is_chip_type3();
    bool is_chip_type4();
    void close_all(u64 lpar);
    ioif_device *device(u32 slot);
    u64 io_base(u32 kind);
    int check_range(u64 addr, u64 size);
    int check_address(u64 addr);
    u32 size_code(u64 size);
    io_allocater *external_allocator(u32 slot);
    io_allocater *internal_allocator(u32 slot);
    int v_22BD9C();
    int map_mmio(u32 slot, u64 addr, u64 c, u64 d, u64 *out);
    int real_address(u32 slot, u64 addr, u64 *out);
    void set_power(u32 flags);
    int unmap_dma(u32 slot, u64 handle, u64 size, u64 shift, u64 real, u64 ioid,
                  int keep);
    int map_dma(u32 slot, u64 handle, u64 size, u64 shift, u64 flags, u64 *real,
                u64 ioid);
    int init();
    int release_io(u32 slot, u64 io);
    int release_handle(u32 slot, u64 handle);
    int allocate_io(u32 slot, u64 size, u64 shift, u64 *out);
    int map_io(u32 slot, u64 size, u64 *bus, u64 shift);

    ioif_device *create_device(u32 slot, u64 base, u32 kind);
    void setup_devices();
    void setup_bus_registers();
    void enable_bus_errors();
    void setup_irqs();
    void create_gbus_driver();
    void create_ebus_driver();
    void create_sdmac();
    void create_error_handler();
};

ioif *get_ioif();

#endif
