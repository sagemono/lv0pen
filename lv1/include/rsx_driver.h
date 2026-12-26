#ifndef LV1_RSX_DRIVER_H
#define LV1_RSX_DRIVER_H

#include "console.h"
#include "cellos_std.h"
#include "rw_spin_lock.h"

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define RSX_ASSERT_IN(c, file, line)                                    \
    do {                                                                \
        if (!(c)) {                                                     \
            console_puts("rsx driver assert failed: " file);            \
            console_puts(" : ");                                        \
            g_console.set_base(10);                                     \
            put_long(line);                                             \
            console_puts("\n");                                         \
            abend("rsx driver assert failed");                          \
        }                                                               \
    } while (0)
#define RSX_ASSERT(c, line)     RSX_ASSERT_IN(c, RSX_FILE, line)
#define RSX_DEVICE_H "/home/work/urag/sdk/sdk_trunk/nv/cellos/src/implementation/driver/rsx/core/device.h"
#define RSX_ASSERT_DEVICE_H(c, line)    RSX_ASSERT_IN(c, RSX_DEVICE_H, line)

#define RSX_ST_NO_ENTRY         0xFFFFFFFAUL
#define RSX_ST_BUSY             0xFFFFFFF7UL
#define RSX_ST_ACCESS           0xFFFFFFFCUL
#define RSX_ST_EXISTS           0xFFFFFFF9UL
#define RSX_ST_NOMEM            0xFFFFFFF5UL
#define RSX_ST_ILLEGAL          0xFFFFFFEFUL
#define RSX_ST_UNSUPPORTED      0xFFFFFFECUL

static inline void rsx_eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}

static inline u64 rsx_time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}

u64 rsx_fuse_bits(u32 first, u32 last, int reverse);

struct rsx_regs {
    char *base;
};
extern rsx_regs g_rsx_regs;

static inline volatile u32 &rsx_reg(u64 off)
{
    return *(volatile u32 *)(g_rsx_regs.base + off);
}

static inline u32 rsx_rd32(u64 off)
{
    __asm__ volatile("eieio");
    return *(volatile u32 *)(g_rsx_regs.base + off);
}

static inline void rsx_wr32(u64 off, u32 v)
{
    __asm__ volatile("eieio");
    *(volatile u32 *)(g_rsx_regs.base + off) = v;
}

template <int LO, int W, int HI = 32 - LO - W> struct rsx_bits {
    u32 hi : HI;
    u32 f : W;
    u32 lo : LO;
};
template <int W, int HI> struct rsx_bits<0, W, HI> {
    u32 hi : HI;
    u32 f : W;
};
template <int LO, int W> struct rsx_bits<LO, W, 0> {
    u32 f : W;
    u32 lo : LO;
};

template <int LO, int W> static inline void rsx_set(u64 off, u32 v)
{
    union {
        u32 raw;
        rsx_bits<LO, W> b;
    } u;
    u.raw = rsx_rd32(off);
    u.b.f = v;
    rsx_wr32(off, u.raw);
}

template <int LO, int W> static inline void mem_set(u32 *p, u32 v)
{
    ((rsx_bits<LO, W> *)p)->f = v;
}

#define rsx_priority_low()      __asm__ volatile("or 1,1,1")
#define rsx_priority_very_low() __asm__ volatile("or 31,31,31" ::: "memory")
#define rsx_priority_medium()   __asm__ volatile("or 2,2,2")

extern rsx_regs g_rsx_ramin;

static inline u32 ramin_rd32(u32 off)
{
    return *(u32 *)((u64)off + (u64)g_rsx_ramin.base);
}

static inline void ramin_wr32(u32 off, u32 v)
{
    *(u32 *)((u64)off + (u64)g_rsx_ramin.base) = v;
}

class rsx_bus {
public:
    virtual ~rsx_bus() { }
    virtual bool detected() = 0;
    virtual u32 chip() = 0;
    virtual const char *name() = 0;
    virtual void init() = 0;
    virtual void v6() = 0;
    virtual void handle_interrupt() = 0;
    virtual void detect() = 0;
    virtual u64 regs_base() = 0;
    virtual u32 regs_size() = 0;
    virtual u64 vram_base() = 0;
    virtual u32 vram_size() = 0;
    virtual u64 v13() = 0;
    virtual u32 v14() = 0;
    virtual u64 attribute(u64 a, u64 b, u64 c, u64 d, u64 e) = 0;
    virtual u32 read32(u32 off) = 0;
    virtual void write32(u32 off, u32 v) = 0;
    virtual u32 modify32(u32 off, u32 mask, u32 v) = 0;
};
rsx_bus *rsx_ioif0_bus_create();
void rsx_ioif0_bus_destroy();
u32 rsx_chip_revision();

class rsx_lock {
public:
    rw_spin_lock m_lock;

    void hw_acquire();
    void hw_release();
    void init();
};
extern rsx_lock *g_rsx_lock;

class rsx_bitmap {
public:
    u64 m_base;
    u64 m_count;
    u64 m_unit;
    u32 m_bits_per_word;
    u64 m_20;
    u32 m_words;
    u64 *m_bits;

    rsx_bitmap(u64 base, u64 count, u64 unit);
    ~rsx_bitmap();
    u32 count();
    void set(u32 index, bool used);
    long release(u64 address, u32 count);
    bool allocate(u32 count, u64 *address);
};

int rsx_debug_create();
void rsx_debug_destroy();
void rsx_delay_usec(u32 us);

class rsx_memory;
class rsx_mem_region;
class rsx_context;
class rsx_channel;
class context_dma;
class nv_class;
class sw_class;

class rsx_clock {
public:
    virtual ~rsx_clock() { }
    virtual const char *name() = 0;
    virtual u32 frequency() = 0;
    virtual void set_frequency(u32 hz) = 0;
    virtual void set_source(u32 source) = 0;
    virtual void bypass() = 0;
    virtual void v7() = 0;
};

class rsx_clock_rsx : public rsx_clock {
public:
    u32 m_kind;
    u32 m_ref;
    u32 m_id;
    u32 m_pll;
    u32 m_coef;
    u32 m_hz;
    u32 m_m;
    u32 m_n;
    u32 m_p;

    rsx_clock_rsx(u32 kind, u32 id);
    ~rsx_clock_rsx() { }
    const char *name();
    void read_pll();
    u32 frequency();
    void set_frequency(u32 hz);
    void set_source(u32 source);
    void bypass();
    void v7();
};

class graph_ctx {
public:
    virtual ~graph_ctx();
    virtual void init_table(const u32 **table, u32 *count) = 0;
    virtual void init_image(u32 off, u32 units, u32 unit_mask) = 0;
    virtual u32 id() = 0;
    virtual u32 size() = 0;
    virtual void offsets(u32 *on, u32 *self, u32 *pad, u32 *valid, u32 *id) = 0;
    virtual void load_hw() = 0;
};

class graph_ctx_rsx : public graph_ctx {
public:
    ~graph_ctx_rsx();
    void init_table(const u32 **table, u32 *count);
    void init_image(u32 off, u32 units, u32 unit_mask);
    u32 id();
    u32 size();
    void offsets(u32 *on, u32 *self, u32 *pad, u32 *valid, u32 *id);
    void load_hw();
};

class rsx_graph {
public:
    u64 m_base;
    u32 m_base_offset;
    u32 m_size;
    u64 m_channel_ctx[16];
    u32 m_channels;
    u32 pad94;
    u32 m_ctx_on;
    u32 m_ctx_self;
    u32 m_ctx_pad;
    u32 m_ctx_valid;
    u32 m_ctx_id;
    u32 padac;
    graph_ctx *m_ctx;
    char padb8[0x194 - 0xB8];
    u32 m_holds;

    void destroy_ctx();
    void enable_interrupts();
    void disable_interrupts();
    void wait_idle();
    bool is_idle();
    u32 hold(bool on);
    void load_ctx_hw();
    void init_hw();
    u32 ctx_size();
    u64 channel_ctx(u32 channel);
    void load_init_table();
    void wait_idle_and_kick(u32 channel);
    void init_channel_ctx(u32 channel);
    void switch_ctx(int dir, u32 channel);
    void init_ctx_area();
    void init();
    void handle_interrupt();
};

class rsx_fifo {
public:
    u64 m_ramfc;
    u32 m_ramfc_size;
    u64 m_ramht;
    u64 m_ramht_size;
    u64 m_ramro;
    u32 m_ramro_size;
    u32 m_was_busy;
    u64 m_user_base;
    u64 m_user;
    u32 m_user_size;
    u32 m_paused;
    u32 m_mode;
    u64 m_params[4];
    u64 m_unused70[2];

    void reset();
    bool pause();
    u64 user_area(u32 channel);
    void set_mode(u32 mode);
    void set_param(int i, u64 v);
    void set_channel_mode(u32 channel, int mode);
    void resume();
    u64 param(int i);
    u64 ramht(u32 channel);
    u64 ramfc(u32 channel);
    void setup();
    void load_channel(u32 channel);
    void disable_channel(u32 channel);
    void enable_channel(u32 channel);
    u32 handle_interrupt();
    void init();
    void set_instance(u32 channel, u32 address);
    void fini();
};

struct audio_shared {
    u64 port0;
    u64 port1;
    u32 magic;
};

class rsx_audio {
public:
    u64 m_port0;
    u64 m_port1;
    u64 m_size;
    u64 m_base;
    u64 m_mapped;
    audio_shared *m_shared;

    void route();
    u64 unmap();
    void init();
    long map(u64 *ea, u64 *size);
    void fini();
};

class hash_table {
public:
    u32 m_entries;
    u32 m_size;
    u64 m_base;
    u32 m_region;
    u32 m_offset;

    void clear();
    void remove(u32 channel, u32 handle);
    void add(u32 channel, u32 handle, u32 instance, u32 engine);
    void init();
};

class rsx_video {
public:
    bool m_debug;
    u32 m_4;
    u32 m_8;
    u32 m_12;
    u32 m_16;
    u32 m_offset[2];
    u32 m_shown[2];
    u32 m_mode[2];
    u32 m_crtc[2];
    u64 m_pending[2];
    u32 m_config[2];
    bool m_80;
    bool m_81;
    bool m_shared;
    bool m_hold[2];
    u32 m_88;
    u32 m_92;
    char pad60[0x78 - 0x60];
    bool m_flip_armed[2];
    u32 m_flip_channel[2];
    u32 m_scale[2];
    void *m_timer[2];
    u64 m_period[2];
    u64 m_delay[2];

    long set_hold(u32 head, int hold);
    void nop(u32 a, u32 b, u32 c);
    void init_output(int n);
    u32 head_of_crtc(u32 crtc);
    u32 crtc_of(u32 head);
    long reset_flip(u64 head, u32 offset);
    long disable_head(u32 head);
#ifdef RSX_VIDEO_GET_U64
    u64 get(u32 head, u32 what);
#else
    u32 get(u32 head, u32 what);
#endif
    long set_mode(u32 head, u32 mode);
    void set_shared(bool shared);
    long release_channel(u32 channel);
    void clear_heads();
    long set_output(u32 head, u32 kind, int lane);
    long set_crtc(u32 head, u32 crtc);
    void fini();
    void set_head_820(u32 head, u32 value);
    long arm_flip(u64 head, u64 on);
    void init();
    long set_flip(rsx_context *ctx, u64 head, u64 kind, u32 value, int scale);
    static void vblank_timer(rsx_video *v);
    void flip_done(u32 head);
    void vblank(u32 head);
    void handle_interrupt();
    long flip(u32 channel, u32 head, int offset);
};

class vfb_region;
class rsx_vfb {
public:
    u64 m_address;
    u64 m_buffer;
    u64 m_offset;
    u32 m_put;
    bool m_active;
    vfb_region *m_region;
    u64 m_r28;
    rsx_context *m_context;
    volatile u32 *m_control;

    rsx_vfb();
    long detach();
    long wait(u64 unused);
    void release();
    long blit(u32 src, u32 dst, u64 size, u64 pitch);
    long map(rsx_context *c, u64 address, u64 size, u64 offset);
};

class context_dma {
public:
    u32 m_handle;
    u64 m_instance;
    u64 m_offset;

    context_dma(u32 handle, u64 instance)
        : m_handle(handle), m_instance(instance), m_offset(0xFFFFFFFFUL) { }

    static u32 instance_size();
    u32 handle();
    u64 instance();
    u32 offset();
    void clear_instance();
    static context_dma *create(u32 handle);
    static void destroy(context_dma *d);
    void set(int target, int kind, u64 address, u32 size);
};

class nv_class {
public:
    u32 m_class;
    u32 m_handle;
    u64 m_instance;

    u32 handle();
    u64 instance();
    static u32 instance_size();
    void release();
    void init(u32 cls, u32 handle);
};

class sw_class {
public:
    u32 m_slot;
    u32 m_class;
    u32 (*m_handler)(u32 channel, u32 method, u32 data);
    u64 m_instance;

    u64 instance();
    u32 class_id();
    u32 call(u32 channel, u32 method, u32 data);
    static bool dispatch(u32 channel, u32 cls, u32 subchannel, u32 method,
                         u32 data, int *result);
    void release();
    void init(u32 cls, u32 (*handler)(u32, u32, u32));
    u32 slot();
};
u32 sw_driver_method(u32 channel, u32 method, u32 data);

class rsx_channel {
public:
    u32 m_id;
    context_dma *m_pushbuf;
    u64 m_ramfc;
    u64 m_ramht;
    u64 m_grctx;

    u32 id();
    u32 fetch_config();
    void init_ramfc();
    void init(u32 id, context_dma *pushbuf);
    static rsx_channel *create(context_dma *pushbuf);
    void fini();
    void bind(nv_class *o);
    u64 user_area();
    void unbind(sw_class *o);
    void unbind(context_dma *o);
    void unbind(nv_class *o);
    void bind(sw_class *o);
    void destroy();
    void bind(context_dma *o);
};

class rsx_master {
public:
    rsx_master();
    ~rsx_master() { fini(); }
#ifdef RSX_MASTER_UNIT
    void setup();
#endif
    void fini();
    void set_lpar(u64 lpar);
};
class rsx_fb {
public:
    u32 m_tags;
    u32 m_vram_size;
    u64 m_vram_base;
    rsx_fb();
    ~rsx_fb();
    void setup();
};
class rsx_event_sink {
public:
    char m_dummy;
    rsx_event_sink();
    ~rsx_event_sink();
    void dump_fifo(rsx_context *c, u32 a, u32 b, u32 d, u32 e, u32 f, u32 g, u32 h, u32 i,
                   u32 j);
    void dump_graph(u32 *info);
    void post(int kind, u32 channel, u32 a, u32 b, u32 c, u32 d);
};
class rsx_eic;
void rsx_eic_release(rsx_eic *e);

struct rsx_timer {
    u64 start;
    u64 starts[7];
    u64 total;
    u64 totals[7];
    u32 count;
    u32 counts[7];
};

class rsx_device {
public:
    u32 m_state;
    u64 m_arg;
    rsx_bus *m_bus;
    u64 m_id;
    rsx_memory *m_memory;
    rsx_context *m_contexts[3];
    rsx_event_sink *m_events;
    u64 m_mapped[16];
    rsx_clock *m_core_clock;
    rsx_clock *m_mem_clock;
    rsx_eic *m_eic;
    rsx_fb *m_fb;
    rsx_graph *m_graph;
    rsx_master *m_master;
    rsx_fifo *m_fifo;
    rsx_audio *m_audio;
    hash_table *m_hash;
    rsx_video *m_video;
    rsx_vfb *m_vfb;
    rsx_bitmap *m_channel_ids;
    rsx_timer m_timer;

    rsx_device(u64 arg, u64 id);
    ~rsx_device();
    u64 unmap(u64 kind);
    u64 map(u64 kind, u64 *address, u64 *size);
    bool find_context(int id, u32 *slot)
    {
        for (u64 i = 0; i < 3; i++) {
            rsx_context *c = m_contexts[i];
            if (c && id == rsx_context_id(c)) {
                *slot = i;
                return true;
            }
        }
        return false;
    }
    static u32 rsx_context_id(rsx_context *c);
};

extern rsx_device *g_rsx_devices[16];
extern u32 g_rsx_device_id;
static inline rsx_device *rsx_device_of(u64 id)
{
    return id < 16 ? g_rsx_devices[id] : 0;
}
rsx_device *rsx_device_get(u64 id);
#ifndef RSX_DEVICE_LOOKUP
#define RSX_DEVICE_LOOKUP rsx_device_get
#endif
inline __attribute__((always_inline)) rsx_device *rsx_get_device()
{
    rsx_device *d = RSX_DEVICE_LOOKUP(g_rsx_device_id);
    RSX_ASSERT_IN(d != 0, RSX_DEVICE_H, 249);
    return d;
}
rsx_device *rsx_driver_device();
u32 rsx_timing();

class rsx_mem_region {
public:
    rsx_memory *m_memory;
    u32 m_handle;
    u64 m_lpar_address;
    u64 m_end;
    u64 m_base;
    u32 m_b_start;
    u32 m_b_end;
    u64 m_c_start;
    u64 m_c_end;
    u64 m_tiles;
    u64 m_zculls;
};
struct stockpile;
class rsx_memory {
public:
    u64 m_lpar;
    u64 m_vram_base;
    u64 m_vram;
    u64 m_vram_size;
    u64 m_vram_unit;
    u64 m_vram_reserved;
    u32 m_tile_base;
    u32 m_tile_count;
    u32 m_zcull_base;
    u32 m_zcull_count;
    u32 m_b_base;
    u32 m_b_count;
    u32 m_b_unit;
    char pad4c[0x60 - 0x4C];
    u64 m_pages;
    u64 m_pages_mapped;
    u64 m_pages_size;
    u64 m_context_unit;
    u64 m_ioif_base;
    u32 m_io_size;
    u64 m_io_mapped;
    u64 m_io_base;
    u64 m_io_unit;
    u64 m_c_base;
    u64 m_c_size;
    u64 m_c_unit;
    rsx_bitmap *m_io_map;
    rsx_bitmap *m_vram_map;
    rsx_bitmap *m_context_map;
    rsx_bitmap *m_object_map;
    rsx_bitmap *m_b_map;
    rsx_bitmap *m_c_map;
    rsx_bitmap *m_tile_map;
    rsx_bitmap *m_zcull_map;
    rsx_bitmap *m_dma_map;
    rsx_mem_region *m_regions[16];
    stockpile *m_pool;

    rsx_memory(u64 lpar, u64 vram_base, u64 vram_size, u64 ioif_base, u32 tile_base,
               u32 tiles, u32 zcull_base, u32 zculls, u32 b_base, u32 b_count, u64 *status);
    ~rsx_memory();
    rsx_mem_region *find(u32 handle);
    u64 units(u64 n);
    u64 region(int kind, u64 *base, u64 *size);
    u64 region_size(int kind);
    u64 region_base(int kind);
    u64 vram_offset(u64 address);
    u64 offset(u64 address);
    rsx_mem_region *allocate(u64 size, u64 b, u64 c, u64 tiles, u64 zculls);
    u64 free(rsx_mem_region *r);
    static void destroy(u64 lpar);
};
extern rsx_memory *g_rsx_memory;
rsx_memory *rsx_memory_create(u64 id);

struct rsx_display_buffer {
    bool valid;
    u32 width;
    u32 height;
    u32 pitch;
    u32 offset;
    u64 address;
    context_dma *dma;
};
class rsx_context {
public:
    u64 m_lpar;
    u32 m_id;
    rsx_mem_region *m_region;
    u64 m_flags;
    u64 m_irq;
    u32 m_slot;
    u64 m_io;
    u64 m_io2;
    u64 m_io_size;
    u64 m_io_page;
    nv_class *m_objects[8];
    sw_class *m_sw;
    context_dma *m_push_dma;
    context_dma *m_dmas[5];
    u64 m_instance_index;
    u64 m_instance;
    u64 m_instance_handle;
    u64 m_notifies_at;
    u64 m_semaphores_at;
    u64 m_fb_at;
    u64 m_reports_at;
    context_dma *m_report_dmas[16];
    context_dma *m_ctx_dmas[8];
    rsx_channel *m_channel;
    u64 m_notifies;
    u64 m_semaphores;
    u64 m_reports;
    bool m_no_irq;
    rsx_display_buffer m_buffers[8];
    u64 m_info_index;
    u64 m_info_lpar;
    char *m_info;

    rsx_context(u64 *status, u64 lpar, rsx_mem_region *r, u64 flags, u32 slot);
    ~rsx_context();
    u32 id();
    u64 driver_info();
    context_dma *buffer_dma(u32 head, u32 buffer);
    u32 take_interrupts();
    u64 release_display_buffer(u32 i);
    void release_dmas();
    void create_dmas();
    context_dma *report_dma(u32 i);
    void release_io();
    void attach_irq();
    void create_channel();
    u64 set_flip_owner(u32 head, int bit);
    u64 iomap(u64 io_offset, u64 lpar_address, u64 size, u64 flags);
    u64 control();
    u64 set_display_buffer(u32 i, u32 width, u32 height, u32 pitch, u32 offset);
    void release_objects();
    void create_objects();
    u64 allocate_io();
    bool init_driver_info();
    bool map_io();
    void setup_fifo(u32 put, u32 get, u32 ref);
    void destroy_channel();
    u64 set_zcull2(u32 i, u32 a, u64 b, u32 offset, u32 c, u32 d, u32 e, u32 f);
    u64 set_zcull(u32 i, u32 a, u64 b, u32 offset, u32 c, u32 d, u32 e);
    u64 set_tile(u32 i, u64 a, u64 b, u32 c, u64 d);
};
rsx_context *rsx_context_find(u32 id);
u32 rsx_context_unit_size();
rsx_context *rsx_context_find_by_channel(u32 channel);
rsx_context *rsx_context_get(u32 slot);
u64 rsx_set_semaphores(u32 i, u32 value, u32 add);
bool rsx_mem_region_in_use(rsx_mem_region *r);
void rsx_contexts_init();
void rsx_flip_owner(u32 head, u32 *id, u32 *bit);
void rsx_contexts_raise_pending();
rsx_context *rsx_context_create(u64 lpar, rsx_mem_region *r, u64 flags);
void rsx_context_destroy(rsx_context *c);
void rsx_contexts_destroy();
void rsx_contexts_post(u32 bit, u32 mask);
void rsx_post();

#endif
