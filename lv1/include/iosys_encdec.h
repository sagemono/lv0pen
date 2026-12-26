#ifndef LV1_IOSYS_ENCDEC_H
#define LV1_IOSYS_ENCDEC_H

#include "iosys_ioif.h"
#include "iosys_storage.h"
#include "spin_lock.h"

extern int g_encdec_debug;

static inline volatile u32 *encdec_reg(u64 base, u64 off)
{
    return (volatile u32 *)((base + off) | 0x8000000000000000UL);
}
static inline void encdec_eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}

struct encdec_desc {
    u32 src;
    u32 src_len;
    u32 dst;
    u32 dst_len;
    u32 next;
    u32 pad14;
    u16 flags;
    u16 cmd;
    u32 pad1C;
};

struct encdec_request {
    u64 usr_addr;
    u32 usr_offset;
    u64 usr_lpar;
    u64 dsc_addr;
    u32 dsc_offset;
    u64 dsc_lpar;
    u64 lbn;
    u32 num;
    u32 secsize;
    u32 key;
    u32 enc_or_dec;
    void (*done)(void *);
    void *done_arg;
    int result;
    u32 kind;
#ifdef ENCDEC_DRIVER_UNIT
    u32 ss_kind;
    u32 ss_io_count;
#else
    u32 ss_io_count;
    u32 pad64;
#endif
    u64 ss_sb_addr;
    u32 pad70;
    u32 key_slot;
    u32 xts;
    u32 pad7c;
};

struct encdec_queue_entry {
    volatile u32 state;
    u32 cmd;
    u64 pad8;
    u64 tag;
    u64 pad18;
    void *in;
    u32 in_len;
    u64 a30;
    void *out;
    u32 out_len;
    u64 a48;
    encdec_request *req;
};

class encdec;
class encdec_driver;

struct encdec_context {
    u32 status;
    u32 command;
    u64 pad8;
    u64 tag;
    char pad18[0x30 - 0x18];
    u64 kset_arg;
    u8 *kset_result;
    u32 pad40;
    u32 done;
    u64 saved_lbn;
    u32 total;
    u32 saved_usr_offset;
    u32 saved_dsc_offset;
    u32 pad5c;
    encdec_queue_entry queue[32];
    volatile u32 queue_index;
    u32 kgen_busy;
    storage_device *client;
    encdec *device;
    encdec_driver *driver;
#ifdef ENCDEC_DRIVER_UNIT
    volatile encdec_request *current;
#else
    encdec_request *current;
#endif
    void *timer;
    void *timer_list;
    u64 padb98;
    u32 timer_armed;
    u32 mode;
#if defined(ENCDEC_UNIT) || defined(ENCDEC_DRIVER_UNIT) || defined(ENCDEC_DEVICE_UNIT)
    volatile u8 busy;
#else
    u8 busy;
#endif
    spin_lock lock;
};

void sub_274814(void *client, u64 tag, u32 status);

class encdec {
public:
    encdec(u64 id, u32 index, encdec_context *ctx);
    virtual ~encdec();

    void clear_kgen();
    u32 test_mode();
#if defined(ENCDEC_DRIVER_UNIT)
    void add_xts(u32 *n, u32 dir, u32 src, u32 dst, u32 len, u32 key)
        __asm__("_ZN6encdec7add_xtsEPjijjjh");
#else
    void add_xts(u32 *n, int dir, u32 src, u32 dst, u32 len, u8 key);
#endif
#if defined(ENCDEC_DRIVER_UNIT)
    void add_iv(u32 *n, u32 sector, u32 count, u64, u32 key)
        __asm__("_ZN6encdec6add_ivEPjjjmh");
#elif defined(ENCDEC_UNIT)
    void add_iv(u32 *n, u32 sector, u32 count, u64, u8 key);
#else
    void add_iv(u32 *n, u64 sector, u32 count, u64, u8 key);
#endif
    static u32 interrupt_reason(encdec *self, encdec_context *ctx);
    int create_region_104(u64 addr, u64 size);
    int create_region_88(u64 addr, u64 size);
    int setup();
    static int interrupt(encdec_context *ctx);
    void print(const char *s);
    void set_key_index(u32 index);
    void set_kgen_seed(const u32 *v);
    void set_kgen_key(const u32 *v);
    void set_kgen_iv(const u32 *v);
    void clear_interrupts();
    u32 key_index();
    void terminate(u32 n);
#ifdef ENCDEC_DRIVER_UNIT
    int edec_ss(u32 buf, u32 ss, u32 enc, u64 count, u32 secsize, u32 key, u32 lbn)
        __asm__("_ZN6encdec7edec_ssEjiimjhj");
#else
    int edec_ss(u32 buf, int ss, int enc, u64 count, u32 secsize, u8 key, u32 lbn);
#endif
    void kgen_flash(u32 src, u32 src_len, u32 dst, u32 dst_len);
#ifdef ENCDEC_DRIVER_UNIT
    int edec_xts(u32 buf, int enc, u64 count, u32 secsize, u32 key, u32 lbn)
        __asm__("_ZN6encdec8edec_xtsEjimjhj");
#else
    int edec_xts(u32 buf, int enc, u64 count, u32 secsize, u8 key, u32 lbn);
#endif
    void read_kgen_out1(u32 *v);
    void read_kgen_out0(u32 *v);
    static void timeout_handler(encdec_context **ctx);
    void set_stg_ss(u32 dir, u32 usr, u64 ss, u32 io_count, u32 lbn, u32 num, u32 secsize,
                    u32 key);
    void set_stg_ss_dbuf(u32 dir, u32 usr, u32 sp, u32 lbn, u32 num, u32 secsize,
                         u32 key);
    void set_stg_ss_dbuf2(u32 dir, u32 usr, u32 buf, u32 lbn, u32 num, u32 secsize,
                          u32 key);
    int kgen_error();
    int kgen_wait_ready();
    int kgen_wait_done();
    int kgen_start();
    void start();
    void xts_xor(u32 offset, u64 in, u64 out, u32 len, u32 secsize);
    int initialize();
    void print_number(u64 v, u32 width, u32 base);
#ifdef ENCDEC_DRIVER_UNIT
    long sb_to_phys(u64 sb, u64 lpar, u64 *phys, u64 *left, u64 *offset);
#else
    int sb_to_phys(u64 sb, u64 lpar, u64 *phys, u64 *left, u64 *offset);
#endif

    u64 m_id;
    ioif_device *m_bus;
    u32 m_index;
    ioif_irq *m_irq;
    iosys_mapped_region *m_regs0;
    iosys_mapped_region *m_dma;
    iosys_mapped_region *m_kgen;
    iosys_mapped_region *m_ring_region;
    iosys_mapped_region *m_buf_region;
    iosys_mapped_region *m_work_region;
    iosys_mapped_region *m_region58;
    u64 m_region60;
    iosys_mapped_region *m_region68;
    char m_timer[0x28];
    char pad98[0xB0 - 0x98];
    encdec_desc *m_ring;
    u32 m_ring_sb;
    u64 *m_buf;
    u32 m_buf_sb;
    u8 *m_work;
    u32 m_work_sb;
    u8 *m_iv;
    u32 m_iv_sb;
    u64 m_page_size;
    u64 m_cached_sb;
    u64 m_cached_phys;
    u64 m_cached_lpar;
    encdec_context *m_ctx;
};

class encdec_driver {
public:
    int kgen_xts(u32 *req, u32 len, u64 addr, u32 size, u64 lpar);
    int kgen_ss(u32 *req, u32 len, u64 addr, u32 size, u64 lpar);
    int edec_dbuf(encdec_request *r);
    int edec_param(u32 *param, u64, u64 dsc, u64, u64 lpar);
    int xts_xor(u64 in, u64 in_lpar, u64 out, u64 out_lpar, u32 num, u32 secsize);
    int edec_xts3_out(encdec_request *r);
    int edec_xts3_in(encdec_request *r);
    int edec_iv(encdec_request *r);
    int edec_storage(encdec_request *r);
    int edec_ss(encdec_request *r);
    int kgen1(u16 *in, u32 in_len, u16 *out, u32 out_len);
    int kset(u64 in, u16 *param, u32 len, u64 arg, u8 *result, u32 size, u64 lpar);
    int kgen2(u16 *in, u32 in_len, u16 *out, u32 out_len);
    void kgen_flash();
    static void run_queue(encdec_driver *drv, encdec_context *ctx);
    static void complete(encdec_driver *drv, encdec_context *ctx);

    encdec *m_device;
#ifdef ENCDEC_DRIVER_UNIT
    volatile encdec_context *m_ctx;
#else
    encdec_context *m_ctx;
#endif
};

#endif
