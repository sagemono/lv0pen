#ifndef LV1_IOSYS_PATAC_H
#define LV1_IOSYS_PATAC_H

#include "iosys_ioif.h"
#include "console.h"
#include "heap.h"
#include "addr_pair.h"
#include "ppe_context.h"
#include "cellos_std.h"
#include "iosys_storage.h"
#include "iosys_encdec.h"

extern int g_encdec_debug;

class sb_patac;
class pata_tp;
class ata_port;
class ata_command;
class atapi_command;
class pata_port;
class encdec_device;

enum {
    SCC_CTL_PIOSHT = 0x000,
    SCC_CTL_PIOCT = 0x004,
    SCC_CTL_MDMACT = 0x008,
    SCC_CTL_MCRCST = 0x00C,
    SCC_CTL_SDMACT = 0x010,
    SCC_CTL_SCRCST = 0x014,
    SCC_CTL_UDENVT = 0x018,
    SCC_CTL_TDVHSEL = 0x020,
    SCC_CTL_MODEREG = 0x024,
    SCC_CTL_ECMODE = 0xF00,
    SCC_CTL_MAEA0 = 0xF50,
    SCC_CTL_MAEC0 = 0xF54,
    SCC_CTL_CCKCTRL = 0xFF0,

    SCC_DMA_CMD = 0x000,
    SCC_DMA_STATUS = 0x004,
    SCC_DMA_TABLE_OFS = 0x008,
    SCC_DMA_INTMASK = 0x010,
    SCC_DMA_INTST = 0x014,
    SCC_DMA_PTERADD = 0x018,
    SCC_ATA_DATA = 0x020,
    SCC_ATA_ERR = 0x024,
    SCC_ATA_NSECT = 0x028,
    SCC_ATA_LBAL = 0x02C,
    SCC_ATA_LBAM = 0x030,
    SCC_ATA_LBAH = 0x034,
    SCC_ATA_DEVICE = 0x038,
    SCC_ATA_STATUS = 0x03C,
    SCC_ATA_ALTSTATUS = 0x040,

    CCKCTRL_ATARESET = 0x00040000,
    CCKCTRL_BUFCNT = 0x00020000,
    CCKCTRL_CRST = 0x00010000,
    CCKCTRL_OCLKEN = 0x00000100,
    CCKCTRL_ATACLKOEN = 0x00000002,
    CCKCTRL_LCLKEN = 0x00000001,
};

static inline volatile u32 *patac_reg(iosys_mapped_region *m, u64 off)
{
    return (volatile u32 *)((m->m_ea + off) | 0x8000000000000000UL);
}
static inline volatile u32 *patac_reg(u64 base, u64 off)
{
    return (volatile u32 *)((base + off) | 0x8000000000000000UL);
}
static inline void patac_eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}
static inline void patac_lwsync()
{
    __asm__ volatile("lwsync" ::: "memory");
}

#ifdef PATAC_DRIVER_UNIT
static inline long patac_tb()
{
    long tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}
#else
static inline u64 patac_tb()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while ((u32)tb == 0);
    return tb;
}
#endif

static inline void *patac_cpu_timers()
{
    void *t = *(void **)sub_2BF304(cpu_id());
    u64 a, b;
    ADDR_PAIR(a, b, sym_6004f0, sym_600070);
    return (char *)a + *(u64 *)((char *)t + 40) - b;
}

struct ata_taskfile {
    u16 feature;
    u16 count;
    u16 lba_low;
    u16 lba_mid;
    u16 lba_high;
    u8 device;
    u8 command;
    u8 lba48;
    u8 protocol;
    u8 pad0e[2];
    u8 dma_read;
    u8 pad11[7];
    void *buf;
    u32 len;
    u32 pad24;
};

struct ata_regs {
    u8 error;
    u8 pad1;
    u16 count;
    u16 lba_low;
    u16 lba_mid;
    u16 lba_high;
    u8 device;
    u8 status;
};

struct ata_status {
    u16 error;
    u16 count;
    u16 lba_low;
    u16 lba_mid;
    u16 lba_high;
    u8 device;
    u8 status;
    u32 lba48;
};

struct atapi_packet {
    u8 cdb[12];
    u8 pad0c[4];
    u8 cdb_len;
    u8 protocol;
    u8 pad12[6];
    u8 dma_read;
    u8 pad19[7];
    void *buf;
    u32 len;
    u32 pad2c;
};

struct atapi_request {
    u8 cdb[32];
    u32 cdb_len;
    u32 count;
    u32 size;
    u32 protocol;
    u32 dma_read;
};

class sb_patac {
public:
    sb_patac(ioif *bus, int port, ata_port *owner);
    virtual ~sb_patac();

    u32 take_interrupt_status();
#ifdef MEDIA_STATUS_U32
    u32 media_status(int bit);
#else
    u64 media_status(int bit);
#endif
    void flush();
    void write_device_control(u32 v);
    u8 read_error();
    u8 read_device();
    u8 read_status();
    u8 read_alt_status();
    void set_pio_timing(int mode);
    void clear_interrupt();
    void enable_interrupt(u32 mask);
    int set_prd_table(u32 sb_addr, u32 size);
    void release();
    void set_udma_mode(unsigned int drive, u8 mode);
    void init_controller();
    void print(const char *s);
    u8 read_lba_high();
    u8 read_lba_mid();
    u8 read_lba_low();
    u16 read_data();
    void write_command(u32 v);
    void write_device_head(u32 v);
    void set_led(int a, int b);
    void write_device(u32 v);
    void write_byte_count_high(u32 v);
    void write_byte_count_low(u32 v);
    void write_lba_high(u32 v);
    void write_lba_mid(u32 v);
    void write_lba_low(u32 v);
    void write_count(u32 v);
    void write_feature(u32 v);
    void write_data(u32 v);
    void assert_reset();
    void release_reset();
    static int media_interrupt(ata_port *port);
    int set_dma(u8 read, void *buf, u32 size);
    void start_timeout(u64 ticks);
    void reset_off();
    void reset_on();
    void set_current_buffer(u64 ea, u32 sb);
    void delay_long();
    void delay_short();
    int dma_buffer(u64 lpar, u64 ea, u64 size, u64 *sb);
    void start_dma(u8 read);
    void phy_setup();
    void hex_dump(const u8 *p, int len);
    void dump_registers(ata_port *p);
    static void timeout_handler_cmd(ata_port *port);
    static void timeout_handler_dma(ata_port *port);
    static void timeout_handler_acte(ata_port *port);
    void print_num(u64 v, u32 digits, u32 base);
    int translate(u64 ea, u64 lpar, u64 *sb, u64 *len);
    void clear_patac_interrupt();
    int handle_interrupt(ata_port *port);
    static int interrupt_handler(ata_port *port);
    bool device_present();
    int connect_bus_driver();
    int initialize();

    void abort_dma();

    ioif *m_bus;
    ioif_device *m_dev;
    int m_port;
    u32 pad1c;
    u64 m_irq_prio;
#ifdef PATAC_DRIVER_UNIT
    u64 m_irq;
#else
    ioif_irq *m_irq;
#endif
    iosys_mapped_region *m_dma_regs;
    iosys_mapped_region *m_ctrl_regs;
    iosys_mapped_region *m_ata_regs;
    iosys_mapped_region *m_prd_region;
    iosys_mapped_region *m_bounce_region;
    ioif_irq *m_media_irq;
    sb_bridge *m_gpio;
    sb_core *m_gpio2;
    ata_port *m_owner;
    void *m_cmd_timer;
    void *m_cmd_timer_list;
    bool m_cmd_timer_armed;
    u8 pad89[7];
    void *m_timer;
    void *m_timer_list;
    bool m_timer_armed;
    u8 pada1[7];
    void *m_acte_timer;
    void *m_acte_timer_list;
    bool m_acte_timer_armed;
    u8 padb9[7];
    u8 *m_prd;
    u32 m_prd_sb;
    u32 padcc;
    u64 m_buf_ea;
    u32 m_buf_sb;
    u32 paddc;
    u64 m_bounce;
    u32 m_bounce_sb;
    u32 m_bounce_size;
    u64 m_page_shift;
    u64 m_page_ea;
    u64 m_page_sb;
    u64 m_page_lpar;
};

struct atapi_target {
    u8 port;
    u8 drive;
};
struct atapi_drive {
    u8 pad[0x3C];
    atapi_target target;
};

struct atapi_toc_format {
    u8 msf;
    u8 format;
    u8 track;
    u8 pad;
};
struct atapi_read_cd {
    u8 type;
    u8 lba[4];
    u8 len[3];
};
struct atapi_read_cd_flags {
    u8 flags[2];
    u8 pad[6];
};

int ata_owner_complete(void *owner, ata_port *port);
void ata_owner_media_changed(void *owner, ata_port *port);
void ata_owner_cable_message(void *owner, int port, ata_port *p, const char *msg);

class ata_port {
public:
    void reset_timeout();
    void reset_handler();

    void fail()
    {
        m_status = 0x2080000;
        ata_owner_complete(m_owner, this);
        if (m_done_pending) {
            m_done_pending = 0;
            m_done(m_done_arg, m_result);
        }
    }

    void start_timer(u64 ticks)
    {
        m_timer_list = patac_cpu_timers();
        u64 tb = patac_tb();
        *(u64 *)m_timer = tb + m_tb_clk * ticks;
        timer_list_add(m_timer_list, m_timer);
    }

#ifdef PATAC_DRIVER_UNIT
    void start_xfer_timer(u64 ticks) volatile
    {
        (void)m_owner;
        m_xfer_timer_list = patac_cpu_timers();
        *(u64 *)m_xfer_timer = patac_tb() + m_tb_clk * ticks;
        timer_list_add(m_xfer_timer_list, m_xfer_timer);
    }
#else
    void start_xfer_timer(u64 ticks)
    {
        m_xfer_timer_list = patac_cpu_timers();
        u64 tb = patac_tb();
        *(u64 *)m_xfer_timer = tb + m_tb_clk * ticks;
        timer_list_add(m_xfer_timer_list, m_xfer_timer);
    }
#endif

    int m_state;
    u32 pad4;
    volatile int m_kind;
    int m_cmd;
    u8 m_mapped;
    u8 pad11[7];
    u8 m_ext;
    u8 pad19[7];
    u64 m_start;
    u64 m_crypt_block;
    int m_count;
    u32 m_flags;
    u64 m_buf;
    u64 m_offset;
    u32 m_sb;
    u32 pad4c[2];
    int m_done_count;
    int m_chunk;
    int m_block_size;
    int m_bounce_half;
    int m_status;
    int m_poll;
    int m_retry;
    int m_phase;
    u32 pad74;
    bool (*m_reply)(ata_port *p);
    void (*m_done)(void *arg, int result);
#ifdef ATA_DONE_PENDING_BOOL
    bool m_done_pending;
#else
    u8 m_done_pending;
#endif
    u8 pad89[3];
    int m_result;
    void *m_done_arg;
    u64 pad98;
    u32 m_irq_mask;
    u32 pada4;
    void (*m_media_cb)(void *arg);
    void *m_media_arg;
    u64 m_lpar;
    u64 m_tb_clk;
    int m_reset_state;
    int m_dma_irqs;
    int m_ata_irq;
    int m_error_reg;
    int m_status_reg;
    u8 m_no_cable;
    u8 paddd[3];
    int m_wait;
    u8 m_translated;
    u8 pade5[3];
    int m_xfer_count;
    int m_xfer_error;
    int m_xfer_done;
    int m_xfer_pending;
    u64 m_xfer_status;
    encdec_request m_crypt;
    pata_tp *m_tp;
    ata_command *m_ata_cmd;
    atapi_command *m_atapi;
    pata_port *m_owner;
    encdec_device *m_encdec;
    sb_patac *m_patac;
#ifdef ATA_SENSE_UNIT
    union {
        u32 *m_out[4];
        u8 m_page[32];
        u8 m_sense[64];
    };
    u8 pad1f0[0x3B0 - 0x1F0];
#else
    union {
        u32 *m_out[4];
        u8 m_page[32];
    };
    u8 m_sense[0x3B0 - 0x1D0];
#endif
    void *m_xfer_timer;
    void *m_xfer_timer_list;
    void *m_timer;
    void *m_timer_list;
    u8 m_media_irq;
    u8 m_hotplug;
    u8 m_no_message;
    u8 m_auto_sense;
    u8 m_gpio2;
    u8 m_sata;
#ifdef ATAPI_DMA_BOOL
    bool m_atapi_dma;
#else
    u8 m_atapi_dma;
#endif
    u8 m_crypt_check;
    u8 m_busy;
    u8 m_cancel;
    u8 pad3da[2];
    int m_drive;
    int m_interrupts;
    u32 m_timing;
    atapi_packet m_last_packet;
    atapi_packet m_error_packet;
    int m_error_interrupts;
    u32 pad44c;
    ata_taskfile m_last_tf;
    int m_last_error;
    char m_id_serial[2][32];
    char m_id_product[2][48];
    char m_id_firmware[2][16];
    u8 m_stopped[2][2];
    u64 m_part_start[2];
    u64 m_part_end[2];
    u8 m_lba48_quirk;
};

class pata_tp {
public:
    void transfer_pio(ata_port *port, u32 len);
    int finish_packet(atapi_packet *p);
    int send_packet(atapi_target target, atapi_packet *p);
    void read_status(ata_status *out);
    int ata_command(atapi_target t, ata_taskfile *tf, ata_regs *regs);
    void start_reset(bool hard);
    void start_soft_reset();
    int device_type(int drive);
    void write_pio(const u8 *buf, u32 len, u32 pad);
    void write_packet(const u8 *cdb, u32 len);
    void read_pio(u8 *buf, u32 len, u32 pad);
    void write_command(u8 cmd);
    void write_packet_regs(const u8 *r);
    void end_lba48();
    int wait_host_idle();
    int select_device(u32 device);
    int wait_device_ready();
    void detect_devices();
    void write_taskfile(ata_taskfile *tf);
    void read_taskfile(ata_regs *r, ata_taskfile *tf);

    void start_timer(u64 ticks)
    {
        m_port->m_timer_list = patac_cpu_timers();
        *(u64 *)m_port->m_timer = patac_tb() + m_port->m_tb_clk * ticks;
        timer_list_add(m_port->m_timer_list, m_port->m_timer);
    }

    sb_patac *m_patac;
    u64 pad8[6];
    ata_port *m_port;
    int m_type[2];
};

class atapi_command {
public:
    void clear()
    {
        u8 *cdb = m_packet.cdb;
        cdb[0] = 0;
        cdb[1] = 0;
        cdb[2] = 0;
        cdb[3] = 0;
        cdb[4] = 0;
        cdb[5] = 0;
        cdb[6] = 0;
        cdb[7] = 0;
        cdb[8] = 0;
        cdb[9] = 0;
        cdb[10] = 0;
        cdb[11] = 0;
    }
    void clear_cdb() { clear(); }
    void clear_all() { clear(); }

    u32 mode_sense(void *buf, u32 page, u32 len);
    u32 get_configuration(u8 rt, u32 start, void *buf, u32 len);
    u32 read_capacity(u32 *buf);
    u32 get_event_status(u8 classes, void *buf, u32 len);
    u32 mode_select(void *buf, u32 len);
    u32 read_toc(atapi_toc_format f, void *buf, u32 len);
    u32 write12(void *buf, u64 lba, u16 count, u32 size);
    u32 read12(void *buf, u64 lba, u16 count, u32 size);
    u32 start_stop(u32 load, u32 start, u32 power);
    int request_sense(void *buf);
    int send_command(void *buf, atapi_request *r);
    long read_cd(void *buf, atapi_read_cd a, atapi_read_cd_flags f, u32 size);

    pata_tp *m_tp;
    atapi_drive *m_drive;
    atapi_packet m_packet;
};

inline void sb_patac::abort_dma()
{
    if (m_acte_timer_armed)
        timer_list_remove(m_acte_timer_list, m_acte_timer);
    timer_list_remove(m_cmd_timer_list, m_cmd_timer);
    ata_port *o = m_owner;
    u64 base = m_ata_regs->m_ea;
    o->m_dma_irqs = 0;
    o->m_ata_irq = 0;
    *patac_reg(base, 0) &= ~1u;
    patac_eieio();
}

struct patac_timer {
    u64 m_deadline;
    u8 m_pad[32];

    patac_timer(void (*fn)(void *), void *arg)
    {
        sw_timer_init(this, 0, (void (*)())fn, arg);
    }
    ~patac_timer() { sw_timer_fini(this); }
};

typedef void (*ata_callback)(void *arg, int status);

class pata_port {
public:
    pata_port(u32 port, encdec_device *encdec);
    ~pata_port();
    int read_error(u8 drive, u8 *error);
    u32 read_write_crypt(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr,
                         u64 lpar, u32 flags, ata_callback cb, void *arg);
    u32 read_write12(u64 start, u32 count, u32 sector_size, u64 addr, u32 flags);
    u32 read12_crypt(u64 start, u32 count, u32 sector_size, u64 addr, u32 flags);
    void set_id_strings(u8 drive, const char *serial, const char *model,
                        const char *firmware);
    void print(const char *s);
    void print_num(u64 v, u32 digits, u32 base);
    void set_pio_timing(int mode);
    u32 get_media_event(u8 drive, u32 *a, u32 *b, u32 *c, ata_callback cb, void *arg);
    int shutdown();
    int flush_cache_ext(u8 drive, ata_callback cb, void *arg);
    int flush_cache(u8 drive, ata_callback cb, void *arg);
#ifdef PATAC_DRIVER_UNIT
    int set_write_cache(u8 drive, int enable, ata_callback cb, void *arg);
#else
    int set_write_cache(u8 drive, bool enable, ata_callback cb, void *arg);
#endif
    u32 identify_packet(u8 drive, void *buf, ata_callback cb, void *arg);
    u32 identify(u8 drive, void *buf, ata_callback cb, void *arg);
    int set_pio_mode(u8 drive, u32 mode, ata_callback cb, void *arg);
    int set_transfer_mode(u8 drive, u32 mode, int sata, ata_callback cb, void *arg);
    void set_media_callback(void (*cb)(void *arg), void *arg);
    u32 start_stop(u8 drive, u32 a, u32 b, u32 c, ata_callback cb, void *arg);
    u32 read_cd(u8 drive, atapi_read_cd cmd, atapi_read_cd_flags flags, u32 sector_size,
                u64 addr, u64 lpar, ata_callback cb, void *arg);
    u32 set_partition(u8 drive, u64 start, u64 end);
    u32 read(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr, u64 lpar,
             u32 flags, ata_callback cb, void *arg);
    u32 verify(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr, u64 lpar,
               u32 flags, ata_callback cb, void *arg);
    int standby_immediate(u8 drive, ata_callback cb, void *arg);
    int smart_enable(u8 drive, ata_callback cb, void *arg);
    int smart_save_attributes(u8 drive, ata_callback cb, void *arg);
    int taskfile(u8 drive, u64 addr, u64 lpar, void *tf, ata_callback cb, void *arg);
    int device_type(u8 drive);
    int packet(u8 drive, u64 addr, u64 lpar, void *packet, ata_callback cb, void *arg);
    int set_auto_sense(u8 drive, u32 on, ata_callback cb, void *arg);
    int stop(u8 drive);
    int set_reset(u8 drive, u32 release, ata_callback cb, void *arg);
    int get_error_report(u8 drive, void *buf);
    int read_error_reg(u8 drive, void *buf);
    int read_alt_status(u8 drive, void *buf);
    u32 upload(u8 drive, u64 addr, u64 lpar, u32 kind, u32 step, u32 size,
               ata_callback cb, void *arg);
    u32 read_toc(u8 drive, atapi_toc_format format, u64 buf, u32 size, ata_callback cb,
                 void *arg);
    u32 mode_select(u8 drive, int a, u32 b, ata_callback cb, void *arg);
    u32 get_configuration(u8 drive, u64 buf, ata_callback cb, void *arg);
    u32 read_capacity(u8 drive, u64 buf, ata_callback cb, void *arg);
    int start(ata_callback cb, void *arg);
    u32 read_write_ss(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr, u64 lpar,
                      u32 flags, ata_callback cb, void *arg, bool ext);
    u32 read_write_ext(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr,
                       u64 lpar, u32 flags, ata_callback cb, void *arg);
    u32 read_write(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr,
                   u64 lpar, u32 flags, ata_callback cb, void *arg);

    u32 m_index;
    u32 pad4;
    ioif *m_ioif;
    union {
        volatile int m_idle;
        volatile ata_port m_ata;
    };
    sb_patac *m_patac;
    pata_tp *m_tp;
    ata_command *m_ata_cmd;
    atapi_command *m_atapi;
    encdec_device *m_encdec;
    patac_timer m_xfer_timer;
    spin_lock m_lock;
    spin_lock m_device_lock;
};
int ata_udma_mode(void *port, u8 udma_modes);

#ifdef PATAC_DRIVER_UNIT
template <class T> static inline void patac_udelay(T &tb_clk, u64 us)
{
    long end = patac_tb() + tb_clk * us;
    __asm__ volatile("mr 1,1");
    while (end > patac_tb())
        ;
    __asm__ volatile("mr 2,2");
}
#else
static inline void patac_spin(u64 n)
{
    u64 end = patac_tb() + n;
    __asm__ volatile("mr 1,1");
    while ((long)end > (long)patac_tb())
        ;
    __asm__ volatile("mr 2,2");
}
#endif

class storage_dma_device : public storage_device {
public:
    storage_dma_device(storage_manager *m, u64 a, iosys_device *second);
    virtual ~storage_dma_device() { }

    iosys_device *m_second;
    u8 m_maps[2][0x410];
};

struct hdd_request {
    u32 m_state;
    u32 m_kind;
    u64 m_8;
    u64 m_tag;
    u64 m_lpar;
    union {
        struct {
            u64 start;
            u32 count;
            u32 pad;
            u64 addr;
            u32 flags;
            u32 pad2;
            u64 real;
        } rw;
        struct {
            u32 cmd;
            u32 pad;
            u64 cmd_addr;
            u64 cmd_real;
            u32 cmd_size;
            u32 pad2;
            u64 data_addr;
            u64 data_real;
            u32 data_size;
        } c;
    };
};

struct hdd_ata_command {
    u8 m_regs[16];
    u32 m_direction;
    u8 m_rest[20];
};
struct hdd_ata_command_bytes {
    u8 b[40];
};

class hdd_device;

struct hdd_context {
    hdd_device *m_hdd;
    pata_port *m_port;
    int m_state;
    u32 pad14;
    u64 m_tag;
    ata_callback m_callback;
    void *m_callback_arg;
    u16 m_identify[256];
    hdd_request m_requests[16];
    u32 m_head;
    u32 pad7b4;
    u64 m_tb_clk;
    u64 m_aborted_tag;
    bool m_aborted;
    u8 pad7c9[7];
    patac_timer *m_timer_ptr;
    void *m_timer_list;
    u64 m_start;
    u32 m_count;
    u32 m_flags;
    u64 m_addr;
    u64 m_lpar;
    bool m_timer_armed;
    volatile u8 m_done;
    u8 pad802[2];
    int m_write_cache;
    hdd_ata_command m_command;
    patac_timer *m_retry_ptr;
    void *m_retry_list;
    u8 m_retry_armed;
    u8 pad841[3];
    int m_retries;
    u64 m_real;
    u32 m_pio_mode;
    u32 pad854;
    patac_timer m_timer;
    patac_timer m_retry;

    static void on_done(void *arg, int status);
    static void on_command_done(void *arg, int status);
    static void on_pio_mode_set(void *arg, int status);
    static void bring_up(void *arg, int status);
    static void on_retry(void *arg);
    static void on_rw_done(void *arg, int status);
    static void on_flush_done(void *arg, int status);
    static void on_write_cache_set(void *arg, int status);
    static void on_timer(void *arg);

    hdd_context() : m_timer(on_timer, this), m_retry(on_retry, this) { }

    void arm_timer() volatile
    {
        m_timer_list = patac_cpu_timers();
        m_timer_ptr->m_deadline = patac_tb() + 16000 * m_tb_clk;
        timer_list_add(m_timer_list, m_timer_ptr);
        m_timer_armed = 1;
    }
    void arm_retry() volatile
    {
        m_retry_list = patac_cpu_timers();
        m_retry_ptr->m_deadline = patac_tb() + 16000 * m_tb_clk;
        timer_list_add(m_retry_list, m_retry_ptr);
        m_retry_armed = 1;
    }
    void schedule_retry() volatile
    {
        if (!m_retry_armed)
            arm_retry();
    }
    bool retry() volatile
    {
        if ((u32)m_retries > 10)
            return false;
        ++m_retries;
        if (!m_retry_armed)
            arm_retry();
        return true;
    }
    bool retry(int state) volatile
    {
        if ((u32)m_retries > 10)
            return false;
        ++m_retries;
        m_state = state;
        if (!m_retry_armed)
            arm_retry();
        return true;
    }
    inline void complete(hdd_device *d, u64 tag, int status) volatile;
    inline void start_next(hdd_device *d) volatile;
    inline void next(int status) volatile;
};

class hdd_device : public storage_dma_device {
public:
    hdd_device(storage_manager *m, u64 a, pata_port *port, storage_device *owner,
               u64 drive, bool no_regions);
    virtual ~hdd_device();
    virtual void v27();
    virtual iosys_device *get_bus_device();
    virtual u64 get_type();
    virtual u64 get_port();
    virtual bool has_regions();
    virtual long v43();
    virtual int v44();
    virtual int abort_request(u64 tag);
    virtual int confirm_request(u64 tag);
    virtual long start_rw(u64 lpar, u64 start, u32 count, u64 addr, u32 flags, u64 *tag);
    virtual long start_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                               u32 data_size, u64 *tag);

    int start(u64 tag, ata_callback cb, void *arg);
    void issue_rw(u64 start, u32 count, u64 addr, u32 flags, u64 tag, u64 lpar, u64 real);
    void issue_command(u32 cmd, u64 cmd_addr, u32 cmd_size, u64 cmd_real, u64 data_addr,
                       u32 data_size, u64 data_real, u64 tag, u64 lpar);
    int queue_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                      u32 data_size, u64 tag, int real);

    void begin_bring_up()
    {
        m_ctx.m_state = 1;
        m_ctx.m_retries = 0;
        if (m_port->identify(m_drive, m_ctx.m_identify, hdd_context::bring_up, &m_ctx) != 0) {
            m_ctx.m_state = 0;
            m_ctx.m_retries = 1;
            m_ctx.schedule_retry();
        }
    }
    void wait_done()
    {
        for (;;) {
            u8 done;
            {
                spin_lock::guard g(m_lock);
                done = m_ctx.m_done;
            }
            if (done)
                break;
#ifdef PATAC_DRIVER_UNIT
            patac_udelay(m_ctx.m_tb_clk, 16000);
#else
            patac_spin(16000 * m_ctx.m_tb_clk);
#endif
        }
    }

    u64 m_n_sectors;
    int m_lba48;
    int m_flush_ext;
    int m_sata;
    u32 pad161c;
    pata_port *m_port;
    u64 m_drive;
    spin_lock *m_lock;
    volatile hdd_context m_ctx;
    bool m_no_regions;
};

inline void hdd_context::complete(hdd_device *d, u64 tag, int status) volatile
{
    if (m_aborted && tag == m_aborted_tag)
        m_aborted = 0;
    else
        d->on_complete(tag, (u32)status);
}

inline void hdd_context::start_next(hdd_device *d) volatile
{
    m_requests[m_head].m_state = 1;
    u32 i;
    for (;;) {
        i = m_head + 1;
        if (i > 15)
            i = 0;
        if (m_requests[i].m_state != 3) {
            if (m_requests[i].m_state == 1)
                return;
            break;
        }
        m_requests[i].m_state = 1;
    }
    m_head = i;
    m_requests[m_head].m_state = 2;
    switch (m_requests[i].m_kind) {
    case 1:
        d->issue_rw(m_requests[i].rw.start, m_requests[i].rw.count, m_requests[i].rw.addr,
                    m_requests[i].rw.flags, m_requests[i].m_tag, m_requests[i].m_lpar,
                    m_requests[i].rw.real);
        break;
    case 2:
        d->issue_command(m_requests[i].c.cmd, m_requests[i].c.cmd_addr, m_requests[i].c.cmd_size,
                         m_requests[i].c.cmd_real, m_requests[i].c.data_addr,
                         m_requests[i].c.data_size, m_requests[i].c.data_real,
                         m_requests[i].m_tag, m_requests[i].m_lpar);
        break;
    }
}

inline void hdd_context::next(int status) volatile
{
    complete(m_hdd, m_tag, status);
    spin_lock::guard g(m_hdd->m_lock);
    start_next(m_hdd);
}

struct bdvd_packet {
    u8 m_cdb[44];
    u32 m_direction;
    u8 m_rest[16];
};
struct bdvd_packet_bytes {
    u8 b[64];
};
struct bdvd_read_cd_args {
    u32 sector_size;
    atapi_read_cd cmd;
    u8 flags[2];
};

class bdvd_device;

struct bdvd_context {
    bdvd_device *m_bdvd;
    pata_port *m_port;
    int m_state;
    u32 m_upload_kind;
    u64 m_upload_addr;
    u64 m_tag;
    ata_callback m_callback;
    void *m_callback_arg;
    u16 m_identify[256];
    hdd_request m_requests[16];
    u32 m_head;
    u32 pad7bc;
    u64 m_tb_clk;
    u64 m_aborted_tag;
    bool m_aborted;
    u8 pad7d1[7];
    patac_timer *m_timer_ptr;
    void *m_timer_list;
    u64 m_start;
    u32 m_count;
    u32 m_flags;
    u64 m_lpar;
    u64 m_addr;
    int m_reread;
    bool m_timer_armed;
    char m_revision[16];
    u8 pad81d[3];
    bdvd_packet m_packet;
    hdd_ata_command m_command;
    patac_timer *m_retry_ptr;
    void *m_retry_list;
    u8 m_retry_armed;
    u8 pad899[3];
    int m_retries;
    u32 m_pio_mode;
    u32 pad8a4;
    patac_timer m_timer;
    patac_timer m_retry;

    static void on_media(void *arg);
    static void on_command_done(void *arg, int status);
    static void on_pio_mode_set(void *arg, int status);
    static void on_upload(void *arg, int status);
    static void on_rw_done(void *arg, int status);
    static void on_timer(void *arg);
    static void bring_up(void *arg, int status);
    static void on_retry(void *arg);

    bdvd_context() : m_timer(on_timer, this), m_retry(on_retry, this) { }

    void arm_timer() volatile
    {
        m_timer_list = patac_cpu_timers();
        m_timer_ptr->m_deadline = patac_tb() + 16000 * m_tb_clk;
        timer_list_add(m_timer_list, m_timer_ptr);
        m_timer_armed = 1;
    }
    void arm_retry() volatile
    {
        m_retry_list = patac_cpu_timers();
        m_retry_ptr->m_deadline = patac_tb() + 16000 * m_tb_clk;
        timer_list_add(m_retry_list, m_retry_ptr);
        m_retry_armed = 1;
    }
    void schedule_retry() volatile
    {
        if (!m_retry_armed)
            arm_retry();
    }
    bool retry() volatile
    {
        if ((u32)m_retries > 4)
            return false;
        ++m_retries;
        schedule_retry();
        return true;
    }
    bool retry(int state) volatile
    {
        if ((u32)m_retries > 4)
            return false;
        ++m_retries;
        m_state = state;
        schedule_retry();
        return true;
    }
    inline void complete(bdvd_device *d, u64 tag, int status) volatile;
    inline void next(int status) volatile;
};

class bdvd_device : public storage_dma_device {
public:
    bdvd_device(storage_manager *m, u64 a, pata_port *port, storage_device *owner,
                u64 drive);
    virtual ~bdvd_device() { }
    virtual void v27()
    {
        m_port->stop(m_drive);
    }
    virtual iosys_device *get_bus_device()
    {
        return (iosys_device *)m_port->m_patac->m_dev;
    }
    virtual u64 get_meddling();
    virtual u64 get_type()
    {
        return 5;
    }
    virtual u64 get_port()
    {
        return (u64)m_port->m_index * 2 + m_drive;
    }
    virtual bool has_regions()
    {
        return false;
    }
    virtual long v43()
    {
        return 0;
    }
    virtual int v44()
    {
        return 0;
    }
    virtual int abort_request(u64 tag);
    virtual int confirm_request(u64 tag);
    virtual long start_rw(u64 lpar, u64 start, u32 count, u64 addr, u32 flags, u64 *tag);
    virtual long start_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                               u32 data_size, u64 *tag);

    void start_next(volatile bdvd_context *c);
    void issue_command(u32 cmd, u64 cmd_addr, u32 cmd_size, u64 cmd_real, u64 data_addr,
                       u32 data_size, u64 data_real, u64 tag, u64 lpar);
    int queue_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                      u32 data_size, u64 tag, int real);
    int start(u64 tag, ata_callback cb, void *arg);

    u32 m_upload_sizes[3];
    u32 m_upload_sizes_b[6];
    u32 pad162c;
    storage_device *m_owner;
    pata_port *m_port;
    u64 m_drive;
    spin_lock *m_lock;
    volatile bdvd_context m_ctx;
};

inline void bdvd_context::complete(bdvd_device *d, u64 tag, int status) volatile
{
    if (m_aborted && tag == m_aborted_tag)
        m_aborted = 0;
    else
        d->on_complete(tag, (u32)status);
}

inline void bdvd_context::next(int status) volatile
{
    complete(m_bdvd, m_tag, status);
    spin_lock::guard g(m_bdvd->m_lock);
    m_bdvd->start_next(this);
}

extern u8 g_patac_hob;

#endif
