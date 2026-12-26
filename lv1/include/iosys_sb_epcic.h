#ifndef LV1_IOSYS_SB_EPCIC_H
#define LV1_IOSYS_SB_EPCIC_H

#include "iosys_ioif.h"

class sb_reg_block {
public:
    u32 m_index;
    u32 m_base_reg;
    u32 m_mask_reg;
    u64 m_offset;
    iosys_mapped_region *m_region;

    sb_reg_block(u32 index, u32 base_reg, u32 mask_reg, u64 offset, iosys_mapped_region *region,
                 iosys_mapped_region *cfg);
    virtual ~sb_reg_block();

    void write8(u64 off, u8 v);
    int read16(u64 off);
    void write16(u64 off, u16 v);
    u32 read32(u64 off);
    u64 address();
    u64 io_address();
    void write32(u64 off, u32 v);
};

class sb_component {
public:
    virtual ~sb_component();
};

class sb_bridge {
public:
    u64 m_id;
    iosys_mapped_region *m_device;
    sb_component *m_dma_page;
    iosys_mapped_region *m_ctl;
    iosys_mapped_region *m_forward1;
    iosys_mapped_region *m_regs;
    iosys_mapped_region *m_forward3;
    iosys_mapped_region *m_block_region;
    sb_reg_block *m_blocks[8];
    u64 m_dma_offset;
    bool m_probed;
    bool m_present;

    sb_bridge(u64 id);
    virtual ~sb_bridge();
    void write_window_mask(u32 v);
#ifdef POST_SB_INIT
    int reset_window();
#endif
    int map_regions();
    int create_reg_blocks();
    int create_dma_page();
    int unmask_errors();
    int initialize();
    void disable_irq(u32 n);
    void route_irq(u32 n);

    bool present()
    {
        if (!m_probed) {
            bool present = false;
            m_probed = true;
            if (m_forward3 != 0) {
                u8 saved = *real_byte(m_forward3->m_ea + 57);
                *real_byte(m_forward3->m_ea + 58) = 0xA5;
                __asm__ volatile("eieio");
                u8 v = *real_byte(m_forward3->m_ea + 57);
                *real_byte(m_forward3->m_ea + 58) = saved;
                present = (u8)(v ^ 0xA5) == 0;
            }
            m_present = present;
        }
        return m_present;
    }
};

class sb_core {
public:
    u64 m_id;
    iosys_mapped_region *m_device;
    iosys_mapped_region *m_ctl;
    iosys_mapped_region *m_regs;
    iosys_mapped_region *m_forward;
    iosys_mapped_region *m_window;
    sb_reg_block *m_blocks[4];
    u64 m_window_size;

    sb_core(u64 id);
    virtual ~sb_core();
    u32 irq_of(int n);
    int map_regions();
    int setup_blocks();
    int unmask_errors();
    int initialize();
    void start();
    u32 block_address(u64 index, int off);
    void write_40(u32 v);
    void set_mode(int on);
    void enable_errors();
    void set_window(u32 index, u32 v);
    void set_translation(int a, int b, u32 c);
    void disable_irq(u32 n);
    void route_irq(u32 n);
};

class sb_dma_page {
public:
    iosys_mapped_region *m_regs;
    iosys_mapped_region *m_handle;
    u32 m_size;
    u64 m_addr;
    u64 m_io;
    u64 m_bus;

    sb_dma_page(iosys_mapped_region *regs);
    virtual ~sb_dma_page();
    int allocate();
    void write_control(u32 v);
    void enable(int on);
    void start(u64 src, u64 dst, u32 size);
    u32 status();
    void stop();
};

struct sb_epcic_slot {
    u32 bus;
    u32 dev;
    u32 payload;
};

class sb_epcic_driver : public pci_host {
public:
    u64 m_regs_base;
    u64 m_regs_size;
    u64 m_window_size;
    u64 m_dma_window_size;
    u64 m_config_base;
    u32 m_state;
    ioif_device *m_device;
    ioif *m_ioif;
    u32 m_chip;
    iosys_mapped_region *m_ctl;
    iosys_mapped_region *m_config;
    iosys_mapped_region *m_memory;
    iosys_reserved_region *m_maps[16];
    spin_lock m_lock;
    u32 m_retry;
    sb_epcic_slot m_slots[4];
    int m_slot_count;

    sb_epcic_driver(ioif_device *dev, ioif *io);
    virtual ~sb_epcic_driver();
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

    void restart_link();
    int setup_bridge();
    int pre_initialize();
    int clear();
    void quiesce();
    int stop();
    void set_windows(u32 size);
    int start();
    int initialize();
};

sb_epcic_driver *get_sb_epcic_driver();

class sdmac {
public:
    u64 m_channel_offset[4];
    ioif *m_ioif;
    ioif_device *m_device;
    iosys_mapped_region *m_regs;
    iosys_mapped_region *m_ctl;
    iosys_mapped_region *m_descriptors;
    ioif_irq *m_irqs[4];
    u64 m_irq_numbers[4];
    bool m_done;

    sdmac(ioif *io, ioif_device *dev);
    virtual ~sdmac();
    void wait(u64 n);
    void end_chain(u64 n);
    int set_descriptor(u64 n, u32 src, u32 dst, u32 size);
    void start(u64 channel, int wait);
    int init();
    static long channel3_done(void *self);
    static long channel2_done(void *self);
    static long channel1_done(void *self);
    static long channel0_done(void *self);
};

struct xdr_segment {
    u64 addr;
    u32 size;
    xdr_segment *next;
};
bool sdmac_check_transfer(xdr_segment *xdr, u32 ddr, u32 size, u64 shift);
#ifdef SDMAC_TRANSFER_UNIT
int sdmac_transfer(xdr_segment *xdr, u32 ddr, u32 size, u64 shift, bool wait);
int sdmac_transfer_wait(xdr_segment *xdr, u32 ddr, u32 size, u64 shift);
#else
int sdmac_transfer(xdr_segment *xdr, u32 ddr, u64 size, u64 shift, bool wait);
int sdmac_transfer_wait(xdr_segment *xdr, u32 ddr, u64 size, u64 shift);
#endif

#endif
