#ifndef LV1_IOSYS_PCI_H
#define LV1_IOSYS_PCI_H

#include "iosys_device.h"
#include "cellos_std.h"

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

class pci_bus;
class ioif;
class ioif_device;
class ioif_irq;

class pci_host {
public:
    virtual ~pci_host();
#ifdef PCIE_BUS_UNIT
    virtual u64 read_config(u32 bus, u32 dev, u32 fn, u32 off) = 0;
#else
    virtual u32 read_config(u32 bus, u32 dev, u32 fn, u32 off) = 0;
#endif
    virtual u32 read(u64 addr, u64 size) = 0;
    virtual u32 read_own_config(u32 off) = 0;
    virtual u32 write_config(u32 bus, u32 dev, u32 fn, u32 off, u32 value) = 0;
    virtual void write(u64 addr, u64 value, u64 size) = 0;
    virtual void write_own_config(u32 off, u32 value) = 0;
    virtual int check_range(u64 addr, u64 size) = 0;
    virtual int translate(u64 addr, u64 size, u64 c, u64 *out) = 0;
    virtual int check_address(u64 addr) = 0;
    virtual int check_address2(u64 addr) = 0;
    virtual int map(u64 size, u64 *out, u64 shift) = 0;
    virtual int map_dma(u64 addr, u64 size, u64 flags, u64 *out) = 0;
    virtual int unmap_dma(u64 addr, u64 size, u64 arg) = 0;
    virtual int unmap(u64 addr) = 0;
    virtual int io_address(u64 addr, u64 *out) = 0;
    virtual int get_ioid(u64 *out) = 0;
    virtual int translate_mmio(u64 addr, u64 *out) = 0;
    virtual int request_irq(long (*fn)(void *), void *arg, u64 irq, ioif_irq **out) = 0;
    virtual int free_irq(ioif_irq *irq, u64 n) = 0;
    virtual long payload_code(u32 bus, u32 dev) = 0;
    virtual long size_code(u32 size) = 0;
    virtual u64 regs_base() = 0;
    virtual u64 window_size() = 0;
    virtual u64 regs_size() = 0;
    virtual u64 dma_window_size() = 0;
};

class pci_bus {
public:
    pci_host *m_host;
    u32 m_bus;
    u64 m_count;
    class pci_device *m_devices[16];
    u64 m_mem_size;
    u64 m_mem_base;
    u64 m_io_size;
    u64 m_io_base;
    u64 m_driver;
    bool m_has_dbgcard;
    u32 m_dbgcard_bus;
    u32 m_dbgcard_dev;
    u32 m_212;
    u32 m_lv2_ether_bus;
    u32 m_lv2_ether_dev;

    pci_bus(u64 a, u64 b);
    virtual ~pci_bus();
    virtual void init();
    virtual u32 read_config(u32 bus, u32 dev, u32 fn, u32 off, u32 size);
    virtual void write_config(u32 bus, u32 dev, u32 fn, u32 off, u32 size, u32 value);
    virtual int check_mmio(u64 addr, u64 size);
    virtual int map_mmio_region(u64 addr, u64 size, u64 flags, u64 *ea);
    virtual int unmap_mmio_region(u64 addr, u64 ea);
    virtual int unmap_mmio(u64 addr);
    virtual int allocate_io(u64 size, u64 *base, u64 shift, u64 lpar);
    virtual int map_io(u64 bus, u64 size, u64 flags, u64 *ea);
    virtual int unmap_io(u64 bus, u64 size, u64 ea, u64 flag);
    virtual int release_io(u64 base);
    virtual int v104(u64 a, u64 b, u64 c, u64 d, u64 e);
    virtual int v112(u64 a, u64 b, u64 c, u64 d, u64 e);
    virtual int translate(u64 bus, u64 *io);
    virtual int get_ioid(u64 *out);
    virtual int translate_mmio(u64 addr, u64 *out);
    virtual class pci_device *create_device(u32 bus, u32 dev, u32 fn, u16 vendor,
                                            u16 device, u32 class_code);
    virtual int get_pcie_cap(u32 bus, u32 dev, u32 fn, u32 *cap);
#ifdef PCI_FIND_CAPABILITY_U32
    virtual u32 find_capability(u32 bus, u32 dev, u32 fn, u32 id);
#else
    virtual int find_capability(u32 bus, u32 dev, u32 fn, u32 id);
#endif
    virtual u32 get_irq_pin(u32 bus, u32 dev, u32 fn);
    virtual void scan(u32 bus, u32 *last);
    virtual void add_function(u32 bus, u32 dev, u32 fn, u16 vendor, u16 device,
                              u32 class_code);
    virtual void assign_memory(u64 index);
    virtual void assign_io(u64 index);
    virtual void v208();
    virtual void scan_listed(u32 bus);

    bool any_open();
    void close_all(u64 lpar);
    u64 config_index(u64 id);

    bool is_dummy_device(u16 vendor, u16 device);
    class pci_device *find_device(u32 bus, u32 dev, u32 fn);
    iosys_device *find_device(u64 id);
    bool is_valid_device(u64 id);
    class pci_device *device_at(u64 index);
    bool is_listed(u16 vendor, u16 device);
    bool is_hidden(u16 vendor, u16 device);
};

struct pci_bar {
    u32 state;
    u8 io;
    u8 is64;
    u8 index;
    u64 addr;
    u64 size;
};

class pci_device : public iosys_device {
public:
    u32 m_bus;
    u32 m_dev;
    u32 m_fn;
    u16 m_vendor;
    u16 m_device;
    u32 m_class;
    u8 m_148[3];
    u8 m_irq_line;
    u64 m_mem_base;
    u64 m_mem_end;
    u64 m_io_base;
    u64 m_io_end;
    pci_bar m_bars[6];
    pci_host *m_host;
    pci_bus *m_pci_bus;
    bool m_forced;
    bool m_allowed;

    pci_device(u64 id, u32 bus, u32 dev, u32 fn, u16 vendor, u16 device, u32 class_code,
               pci_host *host, pci_bus *pci);
    virtual ~pci_device();
    virtual int open(u64 lpar);
    virtual int close(u64 lpar);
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

    u8 assigned_bars();
    bool has_mem_bar(u32 index);
    int get_mem_bar(u32 index, u64 *addr, u64 *size);
    int get_io_bar(u32 index, u64 *addr, u64 *size);
    int in_io_bar(u64 addr);
    u8 read8(u64 addr);
    void write8(u64 addr, u64 value);
    u16 read16(u64 addr);
    void write16(u64 addr, u64 value);
    u32 read32(u64 addr);
    void write32(u64 addr, u64 value);
    void add_io_bar(u8 index, u64 size, u8 is64);
    void add_mem_bar(u8 index, u64 size, u8 is64);
    void write_bars();
#ifdef IOSYS_REPOSITORY_UNIT
    bool is_disabled();
#else
    int is_disabled();
#endif
    void assign_bars(u64 base, u64 end, int io);
    u64 bar_window(int io);
    u64 largest_bar(int io);
};

class dummy_pci_bus : public pci_bus {
public:
    dummy_pci_bus();
    virtual ~dummy_pci_bus();
    virtual void init();
    virtual u32 read_config(u32 bus, u32 dev, u32 fn, u32 off, u32 size);
    virtual void write_config(u32 bus, u32 dev, u32 fn, u32 off, u32 size, u32 value);
    virtual int check_mmio(u64 addr, u64 size);
    virtual int map_mmio_region(u64 addr, u64 size, u64 flags, u64 *ea);
    virtual int unmap_mmio_region(u64 addr, u64 ea);
    virtual int unmap_mmio(u64 addr);
    virtual int allocate_io(u64 size, u64 *base, u64 shift, u64 lpar);
    virtual int map_io(u64 bus, u64 size, u64 flags, u64 *ea);
    virtual int unmap_io(u64 bus, u64 size, u64 ea, u64 flag);
    virtual int release_io(u64 base);
    virtual int v104(u64 a, u64 b, u64 c, u64 d, u64 e);
    virtual int v112(u64 a, u64 b, u64 c, u64 d, u64 e);
    virtual int translate(u64 bus, u64 *io);
    virtual int get_ioid(u64 *out);
    virtual int translate_mmio(u64 addr, u64 *out);
    virtual pci_device *create_device(u32 bus, u32 dev, u32 fn, u16 vendor,
                                      u16 device, u32 class_code);
    virtual int get_pcie_cap(u32 bus, u32 dev, u32 fn, u32 *cap);
#ifdef PCI_FIND_CAPABILITY_U32
    virtual u32 find_capability(u32 bus, u32 dev, u32 fn, u32 id);
#else
    virtual int find_capability(u32 bus, u32 dev, u32 fn, u32 id);
#endif
    virtual u32 get_irq_pin(u32 bus, u32 dev, u32 fn);
    virtual void scan(u32 bus, u32 *last);
    virtual void add_function(u32 bus, u32 dev, u32 fn, u16 vendor, u16 device,
                              u32 class_code);
    virtual void assign_memory(u64 index);
    virtual void assign_io(u64 index);
    virtual void v208();
    virtual void scan_listed(u32 bus);
};

extern pci_bus *g_pci_bus;
pci_bus *get_pci_bus();

extern dummy_pci_bus *g_dummy_pci_bus;
dummy_pci_bus *get_dummy_pci_bus();
class dbgcard_bridge;
dbgcard_bridge *get_dbgcard_bridge();

class pcie_device;
class pcie_root : public pci_host {
public:
#ifdef IOSYS_PCIE_ROOT
    virtual u32 read_config(u32 bus, u32 dev, u32 fn, u32 off);
    virtual u32 read(u64 addr, u64 size);
    virtual u32 read_own_config(u32 off);
    virtual u32 write_config(u32 bus, u32 dev, u32 fn, u32 off, u32 value);
    virtual void write(u64 addr, u64 value, u64 size);
    virtual void write_own_config(u32 off, u32 value);
    virtual int check_range(u64 addr, u64 size);
    virtual int translate(u64 addr, u64 size, u64 c, u64 *out);
    virtual int check_address(u64 addr);
    virtual int check_address2(u64 addr);
    virtual int map(u64 size, u64 *out, u64 shift);
    virtual int map_dma(u64 addr, u64 size, u64 flags, u64 *out);
    virtual int unmap_dma(u64 addr, u64 size, u64 arg);
    virtual int unmap(u64 addr);
    virtual int io_address(u64 addr, u64 *out);
    virtual int get_ioid(u64 *out);
    virtual int translate_mmio(u64 addr, u64 *out);
    virtual int request_irq(long (*fn)(void *), void *arg, u64 irq, ioif_irq **out);
    virtual int free_irq(ioif_irq *irq, u64 n);
    virtual long payload_code(u32 bus, u32 dev);
    virtual long size_code(u32 size);
    virtual u64 regs_base();
    virtual u64 window_size();
    virtual u64 regs_size();
    virtual u64 dma_window_size();
#endif
#define PCIE_ROOT_SLOT(n) virtual void v##n();
    PCIE_ROOT_SLOT(216) PCIE_ROOT_SLOT(224) PCIE_ROOT_SLOT(232) PCIE_ROOT_SLOT(240)
    PCIE_ROOT_SLOT(248) PCIE_ROOT_SLOT(256) PCIE_ROOT_SLOT(264) PCIE_ROOT_SLOT(272)
#undef PCIE_ROOT_SLOT
    virtual u32 max_payload();

    pcie_root(class ioif_device *dev, class ioif *io);
    int init();
    int start();
    int stop();

#ifdef IOSYS_PCIE_ROOT
    virtual ~pcie_root();
    int bring_up();

    u64 m_regs_base;
    u64 m_regs_size;
    u64 m_window_size;
    u64 m_dma_window_size;
    bool m_started;
    ioif_device *m_device;
    ioif *m_ioif;
    u32 m_chip;
    iosys_mapped_region *m_cfg;
    iosys_mapped_region *m_ctl;
    iosys_mapped_region *m_memory;
    iosys_reserved_region *m_maps[32];
    spin_lock m_lock;
#else
    char m_pad8[360 - 8];
#endif
};
pcie_root *get_pcie_root();

class pcie_bus : public pci_bus {
public:
    pcie_root *m_root;
    pcie_device *m_pcie_devices[16];

    pcie_bus(u64 a, u64 b);
    virtual ~pcie_bus();
    virtual void init();
    virtual pci_device *create_device(u32 bus, u32 dev, u32 fn, u16 vendor,
                                      u16 device, u32 class_code);
    virtual u32 get_irq_pin(u32 bus, u32 dev, u32 fn);
    virtual void scan(u32 bus, u32 *last);

    void set_payload_sizes();
};

extern pcie_bus *g_pcie_bus;
pcie_bus *get_pcie_bus();

class sb_dma_device {
public:
    struct window {
        bool m_used;
        u32 m_handle;
        u64 m_lpar;
    };

    spin_lock m_lock;
    ioif *m_io;
    u32 m_slot;
    iosys_device *m_dev;
    iosys_mapped_region *m_win_regs;
    iosys_mapped_region *m_ctl_regs;
    u64 m_48, m_56, m_64, m_72, m_80, m_88, m_96;
    window m_windows[6];
    u64 m_200, m_208;
    u32 *m_216;
    u32 *m_224;
    u64 m_232;
    u32 m_state;

    sb_dma_device(ioif *io, u32 slot)
        : m_io(io), m_slot(slot), m_dev(0), m_win_regs(0), m_ctl_regs(0), m_48(0),
          m_56(0), m_64(0), m_72(0), m_80(0), m_88(0), m_96(0), m_200(0), m_208(0),
          m_216(0), m_224(0), m_232(0), m_state(0)
    {
        for (int i = 0; i < 6; i++)
            m_windows[i].m_used = false;
    }

    int clock_on();
    int reset();
    int clock_off();
    int set_window(u32 index, u64 handle, u32 size, u64 endian);
    int allocate_dma(u64 lpar, u64 size, u64 page_size, u64 flags, u64 *region,
                     u32 *where);
    int free_dma(u64 lpar, u64 region, u32 *where);
    int close(u64 lpar);
    int open(u64 lpar);

    void setup();
    void pair(sb_dma_device *other);
    int start();

    static void close_all(u64 lpar);
    static void stop_clocks();
    static int create();
};
sb_dma_device *get_sb_dma_device(u64 index);

class pcie_device : public pci_device {
public:
    pcie_device(u64 id, u32 bus, u32 dev, u32 fn, u16 vendor, u16 device, u32 class_code,
                pci_host *host, pci_bus *pci);
    virtual ~pcie_device();
};

inline volatile u8 *real_byte(u64 addr)
{
    return (volatile u8 *)(addr | 0x8000000000000000UL);
}

#endif
