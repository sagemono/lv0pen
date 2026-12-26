#define RSX_VIDEO_GET_U64
#include "rsx_driver.h"
#include "heap.h"
#include "addr_pair.h"
#include "loader_param.h"
#include "cpu.h"
#include "ppe_context.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;
static second_unit s_second_unit;

#define RSX_FILE "object/video_rsx.cc"

rsx_context *rsx_context_find_by_channel(u32 channel);
rsx_context *rsx_context_get(u32 index);
context_dma *rsx_context__buffer_dma(rsx_context *c, u32 head, u32 index);
u32 rsx_context__id(rsx_context *c);
void rsx_flip_owner(u32 head, u32 *a, u32 *b);

extern u32 g_vblank_pending;
extern u64 g_rsx_debug_time;
extern u32 g_rsx_debug_count;

struct rsx_fb_range {
    u64 pad0;
    u64 base;
    u64 start;
};
struct rsx_fb_window {
    rsx_fb_range *range;
    u64 pad8;
    u64 offset;
    u64 end;
};

static inline rsx_fb_window *context_window(rsx_context *c)
{
    return (rsx_fb_window *)c->m_region;
}

struct head_report {
    u64 pad0;
    u64 flip_time;
    u32 flags;
    u32 offset;
    u32 b;
    u32 a;
    u32 field;
    u32 vblank_lo;
    u64 scan_time;
    u32 line;
    u32 pad34;
    u64 vblanks;
    u32 vblank_field;
    u32 vblank_hi;
};

static inline char *context_info(rsx_context *c)
{
    return c->m_info;
}

struct head_times {
    u64 flip_time;
    u32 flags;
    u32 offset;
    u32 b;
    u32 a;
    u32 field;
    u32 vblank_lo;
    u64 scan_time;
    u32 line;
    u32 pad2c;
    u64 vblanks;
    u32 vblank_field;
    u32 vblank_hi;
    void count_vblank(u32 f, u64 t)
    {
        vblank_field = f;
        vblank_lo = t;
        vblank_hi = t >> 32;
        vblanks++;
    }
};

struct channel_info {
    char pad[0x10B8];
    head_times heads[2];
};

struct rsx_debug_stats {
    u64 start;
    u64 t0;
    u64 t1;
    char rest[160 - 0x18];
};

static inline volatile u32 *crtc_reg(u32 crtc, u64 off)
{
    return (volatile u32 *)((u32)(crtc << 13) + ((u64)g_rsx_regs.base + off));
}

static inline u32 crtc_rd(u32 crtc, u64 off)
{
    __asm__ volatile("eieio");
    return *crtc_reg(crtc, off);
}

static inline u32 reg_rd(u32 at, u64 off)
{
    __asm__ volatile("eieio");
    return *(volatile u32 *)(at + ((u64)g_rsx_regs.base + off));
}

static inline void crtc_clear(u32 at, u64 off)
{
    __asm__ volatile("eieio");
    volatile u32 *p = (volatile u32 *)(at + ((u64)g_rsx_regs.base + off));
    (void)*p;
    __asm__ volatile("eieio");
    *p = 0;
}

static inline void crtc_wr(u32 crtc, u64 off, u32 v)
{
    __asm__ volatile("eieio");
    *crtc_reg(crtc, off) = v;
}

static inline volatile u32 *crtc_reg_at(u32 crtc, u64 off)
{
    return (volatile u32 *)((u32)(crtc << 13) + (u64)g_rsx_regs.base + off);
}

static inline void crtc_wr_at(u32 crtc, u64 off, u32 v)
{
    __asm__ volatile("eieio");
    *crtc_reg_at(crtc, off) = v;
}

static inline u32 crtc_rd_at(u32 crtc, u64 off)
{
    __asm__ volatile("eieio");
    return *crtc_reg_at(crtc, off);
}

template <int LO, int W> static inline void crtc_set(u32 crtc, u64 off, u32 v)
{
    union {
        u32 raw;
        rsx_bits<LO, W> b;
    } u;
    __asm__ volatile("eieio");
    u.raw = *crtc_reg_at(crtc, off);
    u.b.f = v;
    crtc_wr_at(crtc, off, u.raw);
}

static inline void *cpu_timers()
{
    void *t = *(void **)sub_2BF304(cpu_id());
    u64 a, b;
    ADDR_PAIR(a, b, sym_6004f0, sym_600070);
    return (char *)a + *(u64 *)((char *)t + 40) - b;
}

long rsx_video::set_hold(u32 head, int hold)
{
    long rc = (long)0xFFFFFFEF;
    if (head <= 1) {
        rc = 0;
        m_hold[head] = hold != 0;
    }
    return rc;
}

void rsx_video::nop(u32, u32, u32)
{
}

void rsx_video::init_output(int n)
{
    switch ((u32)n) {
    case 0:
        rsx_set<0, 5>(0x8C004, 9);
        rsx_set<16, 4>(0x8C004, 5);
        break;
    case 1:
        rsx_set<0, 5>(0x8C014, 0xD);
        rsx_set<16, 4>(0x8C014, 7);
        break;
    case 2:
        rsx_set<0, 5>(0x8C024, 9);
        rsx_set<16, 4>(0x8C024, 5);
        break;
    case 3:
        rsx_set<0, 5>(0x8C034, 0xD);
        rsx_set<16, 4>(0x8C034, 7);
        break;
    }
    u64 r = (u32)(16 * n) + (u64)0x8C004;
    rsx_set<31, 1>(r, 0);
    rsx_set<28, 2>(r, 1);
    rsx_set<24, 1>(r, 0);
    rsx_set<23, 1>(r, 1);
    rsx_set<8, 3>(r, 0);
    rsx_wr32(r + 4, 2);
    rsx_wr32(r + 8, 10);
}

u32 rsx_video::head_of_crtc(u32 crtc)
{
    RSX_ASSERT(crtc <= 3, 228);
    u32 head = 0;
    if (m_crtc[0] != crtc)
        head = -1;
    if (m_crtc[1] == crtc)
        head = 1;
    return (crtc & ~1) | head;
}

u32 rsx_video::crtc_of(u32 head)
{
    RSX_ASSERT(head <= 3, 220);
    return (head & ~1) | m_crtc[head & 1];
}

long rsx_video::reset_flip(u64 head, u32 offset)
{
    if (head > 1)
        return (long)0xFFFFFFEF;
    u32 crtc = crtc_of(head);
    m_flip_channel[head] = 0;
    m_flip_armed[head] = false;
    m_scale[head] = 0x10000;
    crtc_set<0, 1>(crtc, 0x600810, 0);
    crtc_set<1, 1>(crtc, 0x600810, 1);
    crtc_set<2, 1>(crtc, 0x600810, 1);
    crtc_set<4, 1>(crtc, 0x600810, 0);
    crtc_set<12, 1>(crtc, 0x600810, 1);
    crtc_set<13, 1>(crtc, 0x600810, 0);
    crtc_set<14, 1>(crtc, 0x600810, 0);
    crtc_set<16, 1>(crtc, 0x600810, 1);
    crtc_set<20, 8>(crtc, 0x600810, 0x40);
    crtc_set<28, 1>(crtc, 0x600810, 1);
    crtc_wr_at(crtc, 0x60080C, offset);
    u32 scale = m_scale[head];
    __asm__ volatile("eieio" ::: "memory");
    *crtc_reg(crtc, 0x680300) = scale;
    return 0;
}

long rsx_video::disable_head(u32 head)
{
    long rc = (long)0xFFFFFFEF;
    switch (head) {
    case 0:
    case 1:
        crtc_set<31, 1>(crtc_of(head), 0x680404, 0);
        rc = 0;
    }
    return rc;
}

u64 rsx_video::get(u32 head, u32 what)
{
    if (head > 1)
        return 255;
    switch (what) {
    case 1:
        return ((u8 *)&m_config[head])[2];
    case 2:
        return ((u8 *)&m_config[head])[1];
    case 16:
        return m_mode[head];
    case 17:
        return crtc_of(head);
    default:
        return 0;
    }
}

long rsx_video::set_mode(u32 head, u32 mode)
{
    if (head > 1)
        return (long)0xFFFFFFEF;
    switch ((int)__builtin_expect((u32)(mode - 1) > 3, 0)) {
    case 0:
        break;
    default:
        return (long)0xFFFFFFEF;
    }
    m_mode[head] = mode;
    rsx_set<0, 1>((u32)(16 * crtc_of(head)) + (u64)0x8C000, 1);
    u32 total = crtc_rd(crtc_of(head), 0x680804) & 0xFFFF;
    u32 start = crtc_rd(crtc_of(head), 0x68080C);
    u64 per = 100000 * tb_clk() / (u32)(50 * total);
    m_period[head] = (u32)(per * 2);
    m_delay[head] = (total - (u16)start) * (u32)per;
    for (u32 i = 0; i != 2; i++) {
        if (m_shared || i == head) {
            if (mode == 2)
                crtc_set<0, 2>(crtc_of(i), 0x600804, 1);
            else
                crtc_set<0, 2>(crtc_of(i), 0x600804, 2);
        }
    }
    return 0;
}

void rsx_video::set_shared(bool shared)
{
    m_shared = shared;
    if (!shared) {
        set_mode(0, m_mode[0]);
        set_mode(1, m_mode[1]);
    }
}

long rsx_video::release_channel(u32 channel)
{
    for (u32 i = 0; i != 2; i++) {
        u32 crtc = crtc_of(i);
        if (m_flip_channel[i] == channel) {
            m_flip_armed[i] = false;
            m_flip_channel[i] = 0;
            crtc_set<0, 1>(crtc, 0x600810, 0);
            crtc_wr_at(crtc, 0x680300, m_scale[i]);
        }
    }
    return 0;
}

void rsx_video::clear_heads()
{
    rsx_set<0, 5>(0x600600, 0);
    rsx_set<0, 5>(0x602600, 0);
}

long rsx_video::set_output(u32 head, u32 kind, int lane)
{
    if (head > 1)
        return (long)0xFFFFFFEF;
    u32 n = crtc_of(head);
    switch (lane) {
    case 1:
        break;
    case 2:
        n += 2;
        break;
    default:
        return (long)0xFFFFFFEF;
    }
    u64 r = (u32)(16 * n) + (u64)0x8C000;
    switch (kind) {
    case 3:
        rsx_set<0, 1>(r, 0);
        (void)rsx_rd32(r + 8);
        rsx_wr32(r + 8, 900900);
        (void)rsx_rd32(r + 12);
        rsx_wr32(r + 12, 0);
        rsx_set<28, 2>(r + 4, 0);
        rsx_set<0, 5>(r + 4, 0x14);
        rsx_set<31, 1>(r + 4, 1);
        rsx_set<24, 1>(r + 4, 1);
        rsx_set<23, 1>(r + 4, 0);
        rsx_set<16, 4>(r + 4, 0);
        rsx_set<8, 3>(r + 4, 0);
        rsx_set<0, 1>(r, 1);
        break;
    case 4:
        rsx_set<0, 1>(r, 0);
        break;
    case 1:
    case 2:
        rsx_set<0, 1>(r, 0);
        init_output(n);
        rsx_set<0, 1>(r, 1);
        break;
    default:
        return (long)0xFFFFFFEF;
    }
    m_config[head] = (m_config[head] & ~(255 << (8 * lane))) | (kind << (8 * lane));
    return 0;
}

long rsx_video::set_crtc(u32 head, u32 crtc)
{
    long rc = (long)0xFFFFFFEF;
    if (head <= 1 && crtc <= 1) {
        rc = 0;
        m_crtc[head] = crtc;
    }
    return rc;
}

void rsx_video::fini()
{
    rsx_wr32(0x600140, 0);
    rsx_wr32(0x602140, 0);
    rsx_wr32(0x8C140, 0);
    for (u32 i = 0; i != 2; i++) {
        if (m_timer[i] != 0) {
            timer_list_remove(cpu_timers(), m_timer[i]);
            void *t = m_timer[i];
            if (t != 0) {
                sw_timer_fini(t);
                operator delete(t);
            }
            m_timer[i] = 0;
        }
    }
}

void rsx_video::set_head_820(u32 head, u32 value)
{
    crtc_wr(crtc_of(head), 0x600820, value);
}

long rsx_video::arm_flip(u64 head, u64 on)
{
    if (head > 1)
        return (long)0xFFFFFFEF;
    u32 crtc = crtc_of(head);
    u32 v;
    if (on == 1) {
        if (!m_flip_armed[head])
            return (long)0xFFFFFFEF;
        v = crtc_rd(crtc, 0x600810) | 1;
    } else if (on == 2) {
        v = crtc_rd(crtc, 0x600810) & ~1;
    } else {
        return (long)0xFFFFFFEF;
    }
    crtc_wr(crtc, 0x600810, v);
    crtc_wr_at(crtc, 0x680300, m_scale[head]);
    return 0;
}

void rsx_video::init()
{
    m_8 = -1;
    m_crtc[1] = 1;
    m_offset[0] = -1;
    m_offset[1] = -1;
    m_4 = -1;
    m_92 = 2;
    m_crtc[0] = 0;
    m_12 = 0;
    m_16 = 0;
    m_mode[0] = 2;
    m_mode[1] = 2;
    m_80 = false;
    m_81 = false;
    m_shared = false;
    m_88 = 0;
    set_mode(0, 2);
    set_mode(1, m_mode[1]);
    for (u64 r = 0x8C004; r != 0x8C004 + 6 * 16; r += 16) {
        rsx_set<31, 1>(r, 1);
        rsx_set<28, 2>(r, 0);
        rsx_set<24, 1>(r, 1);
        rsx_set<16, 4>(r, 0);
        rsx_set<8, 3>(r, 0);
        rsx_wr32(r + 4, 1);
    }
    init_output(0);
    init_output(1);
    for (u32 i = 0; i != 2; i++) {
        if (i == 0)
            rsx_set<0, 5>(0x8C044, 0xA);
        else if (i == 1)
            rsx_set<0, 5>(0x8C054, 0xE);
        rsx_wr32(0x8C048 + 16 * (u64)i, -1);
        rsx_wr32(0x8C04C + 16 * (u64)i, 0);
        rsx_set<0, 1>(0x8C040 + 16 * (u64)i, 1);
        m_pending[i] = 0;
    }
    m_config[1] = 0x20200;
    m_config[0] = 0x20200;
    rsx_set<0, 1>(0x8C140, 1);
    rsx_set<4, 1>(0x8C140, 1);
    rsx_set<8, 1>(0x8C140, 1);
    rsx_set<12, 1>(0x8C140, 1);
    rsx_set<16, 1>(0x8C140, 0);
    rsx_set<20, 1>(0x8C140, 0);
    rsx_set<31, 1>(0x4000A4, 0);
    m_hold[1] = false;
    m_hold[0] = false;
    u64 debug = 0;
    loader_param_get(loader_params(), "sys.lv1.rsxdebug", &debug);
    m_debug = debug == 4;
    void *t = operator new(40, std::nothrow);
    if (t != 0)
        sw_timer_init(t, 0, (void (*)())vblank_timer, this);
    m_timer[0] = t;
    t = operator new(40, std::nothrow);
    if (t != 0)
        sw_timer_init(t, 0, (void (*)())vblank_timer, this);
    m_timer[1] = t;
    RSX_ASSERT(m_timer[0] != 0, 162);
    RSX_ASSERT(t != 0, 163);
    for (u32 i = 0; i != 2; i++)
        reset_flip(i, 0);
    for (u32 i = 0; i <= 1; i++)
        crtc_set<31, 1>(crtc_of(i), 0x680404, 0);
}

long rsx_video::set_flip(rsx_context *ctx, u64 head, u64 kind, u32 value, int scale)
{
    RSX_ASSERT(ctx != 0, 1488);
    if (head > 1)
        return (long)0xFFFFFFEF;
    u32 crtc = crtc_of(head);
    if (kind == 2) {
        rsx_fb_window *w = context_window(ctx);
        u64 off = w->offset;
        u64 start = w->range->start;
        u64 base = w->range->base;
        u64 a = base + off - start - rsx_get_device()->m_bus->vram_base() + value;
        rsx_fb_window *w2 = context_window(ctx);
        u32 size = (int)w2->end - (int)w2->offset;
        if ((a & 0x7FF) == 0 && size > value && value + 0x4000 <= size) {
            m_flip_armed[head] = true;
            crtc_wr(crtc, 0x60080C, a);
            m_flip_channel[head] = rsx_context__id(ctx);
            return 0;
        }
        return (long)0xFFFFFFEF;
    }
    if (kind > 2) {
        if (kind == 3) {
            u32 v = 0x10000;
            if (scale != 0)
                v = scale << 16;
            v |= (u16)value;
            m_scale[head] = v;
            crtc_wr_at(crtc, 0x680300, v);
            return 0;
        }
        if (kind == 4) {
            if (value == 1) {
                crtc_set<16, 1>(crtc, 0x600810, 1);
                crtc_set<20, 8>(crtc, 0x600810, 0x40);
                return 0;
            }
            if (value == 2) {
                crtc_set<16, 1>(crtc, 0x600810, 0);
                crtc_set<20, 8>(crtc, 0x600810, 0x20);
                return 0;
            }
        }
        return (long)0xFFFFFFEF;
    }
    if (kind != 1)
        return (long)0xFFFFFFEF;
    rsx_fb_window *w = context_window(ctx);
    u64 off = w->offset;
    u64 start = w->range->start;
    u64 base = w->range->base;
    return reset_flip(head, (int)base + (int)off - (int)start - rsx_get_device()->m_bus->vram_base());
}

void rsx_video::vblank_timer(rsx_video *v)
{
    rw_spin_lock::writer_lock guard(&g_rsx_lock->m_lock);
    u32 pending;
    for (pending = g_vblank_pending; __builtin_expect(pending != 0, 1); pending &= pending - 1) {
        u32 head = 31 - __builtin_clz(pending & -pending);
        u64 tb = rsx_time_base();
        u64 at = ((u64)head << 6) + 4272;
        for (u32 i = 0; i != 16; i++) {
            rsx_context *c = rsx_context_get(i);
            if (c == 0)
                continue;
            char *info = context_info(c);
            if (info == 0)
                continue;
            head_report *r = (head_report *)(info + at);
            head_times *h = (head_times *)(info + at + 8);
            h->flags = (h->flags | 0x80000000) & ~0x40000000;
            u32 b, a;
            rsx_flip_owner(head, &a, &b);
            h->offset = v->m_shown[head];
            h->b = b;
            h->a = a;
            r->flip_time = tb;
            h->field = (crtc_rd(v->crtc_of(head), 0x60014C) >> 4) & 1;
        }
        rsx_set_semaphores(head, 0, 0);
        rsx_contexts_post(head + 3, 255);
    }
    g_vblank_pending = pending;
}

void rsx_video::flip_done(u32 head)
{
    int fired = 0;
    if (m_offset[head] != (u32)-1) {
        u32 crtc = crtc_of(head);
        if (m_mode[head] != 2) {
            if (!m_shared) {
                crtc_wr(crtc, 0x600800, m_offset[head]);
            } else {
                rsx_wr32(0x600800, m_offset[head]);
                rsx_wr32(0x602800, m_offset[head]);
            }
            u32 mode = m_mode[head];
            if (mode == 1 || mode == 3) {
                u64 delay = m_period[head];
                g_vblank_pending |= 1 << head;
                if (m_hold[head]) {
                    if ((crtc_rd(crtc, 0x600808) & 0x10000) != 0
                        || (crtc_rd(crtc, 0x600808) & 0xFFF) == 0)
                        delay = m_delay[head];
                }
                u64 tb = rsx_time_base();
                void *timers = cpu_timers();
                timer_list_remove(timers, m_timer[head]);
                *(u64 *)m_timer[head] = delay + tb;
                timer_list_add(timers, m_timer[head]);
                goto done;
            }
        }
        fired = 0;
        if (m_pending[head] == 0) {
            rsx_set_semaphores(head, 0, 0);
            rsx_contexts_post(head + 3, 255);
            fired = 1;
        }
        m_pending[head] = 0;
    }
    u64 tb = rsx_time_base();
    u64 at = ((u64)head << 6) + 4272;
    for (u32 i = 0; i != 16; i++) {
        rsx_context *c = rsx_context_get(i);
        if (c == 0)
            continue;
        char *info = context_info(c);
        if (info == 0)
            continue;
        head_report *r = (head_report *)(info + at);
        head_times *h = (head_times *)(info + at + 8);
        h->flags = (h->flags | ((u32)fired << 31)) & ~0x40000000;
        if (!fired)
            continue;
        u32 b, a;
        rsx_flip_owner(head, &a, &b);
        h->offset = m_shown[head];
        h->b = b;
        h->a = a;
        r->flip_time = tb;
        h->field = (crtc_rd(crtc_of(head), 0x60014C) >> 4) & 1;
    }
    if (!fired)
        return;
done:
    m_offset[head] = -1;
}

void rsx_video::vblank(u32 head)
{
    if (head == (u32)-1)
        return;
    flip_done(head);
    u64 t = t_interrupt_time;
    u32 field = (crtc_rd(crtc_of(head), 0x60014C) & 0x10) != 0;
    u64 at = ((u64)head << 6) + 4272;
    for (u32 i = 0; i != 16; i++) {
        rsx_context *c = rsx_context_get(i);
        if (c == 0)
            continue;
        char *info = context_info(c);
        if (info == 0)
            continue;
        head_times *h = (head_times *)(info + at + 8);
        h->count_vblank(field, t);
    }
    rsx_contexts_post(head, 255);
    crtc_clear((crtc_of(head) + 4) << 4, 0x8C00C);
}

void rsx_video::handle_interrupt()
{
    u32 status = rsx_rd32(0x8C100);
    rsx_wr32(0x8C100, status);
    for (u32 i = 0; i != 2; i++)
        if (status & (1 << (4 * i)))
            vblank(head_of_crtc(i));
    for (u32 i = 2; i <= 3; i++) {
        if (!(status & (1 << (4 * i))))
            continue;
        u32 head = head_of_crtc(i & 1);
        if (head == (u32)-1)
            continue;
        for (u32 j = 0; j != 16; j++) {
            rsx_context *c = rsx_context_get(j);
            if (c == 0)
                continue;
            char *info = context_info(c);
            if (info == 0)
                continue;
            head_times *h = &((channel_info *)info)->heads[head];
            h->scan_time = rsx_time_base();
            h->line = crtc_rd(crtc_of(head), 0x600808) & 0xFFF;
        }
        rsx_contexts_post(head + 10, 255);
    }
    bool debug = (status & 0x10) && m_debug;
    if (debug) {
        if (g_rsx_debug_count++ > 1800) {
            g_rsx_debug_time = rsx_time_base();
            rsx_device *d = rsx_device_get(g_rsx_device_id);
            rsx_debug_stats *s = d != 0 ? (rsx_debug_stats *)&d->m_timer : 0;
            memset_stub(s, 0, 160);
            d = rsx_device_get(g_rsx_device_id);
            s = d != 0 ? (rsx_debug_stats *)&d->m_timer : 0;
            if (s != 0)
                s->t0 = rsx_time_base();
            d = rsx_device_get(g_rsx_device_id);
            s = d != 0 ? (rsx_debug_stats *)&d->m_timer : 0;
            if (s != 0)
                s->t1 = rsx_time_base();
            g_rsx_debug_count = 0;
        }
    }
}

#define crtc_active(crtc) \
    ({ bool active_ = (crtc_rd_at(crtc, 0x600808) & 0x3000) == 0x1000; active_; })

long rsx_video::flip(u32 channel, u32 head, int offset)
{
    rsx_context *ctx = rsx_context_find_by_channel(channel);
    RSX_ASSERT(ctx != 0, 839);
    RSX_ASSERT(context_window(ctx) != 0, 840);
    if (head > 1)
        return (long)0xFFFFFFEF;
    u32 crtc = crtc_of(head);
    if (offset < 0) {
        rsx_context *c = rsx_context_find_by_channel((offset >> 8) & 0xFF);
        if (c != 0) {
            context_dma *d = rsx_context__buffer_dma(c, head, offset & 0xF);
            if (d != 0)
                m_offset[head] = d->offset();
        }
    } else {
        rsx_fb_window *w = context_window(ctx);
        rsx_fb_range *r = w->range;
        s64 off = w->offset;
        u64 bus = r->base + (off - r->start) - rsx_get_device()->m_bus->vram_base();
        m_offset[head] = offset + bus;
    }
    rsx_contexts_post(head + 5, 255);
    u64 at = ((u64)head << 6) + 4272;
    for (u32 i = 0; i != 16; i++) {
        rsx_context *c = rsx_context_get(i);
        if (c == 0)
            continue;
        char *info = context_info(c);
        if (info == 0)
            continue;
        ((head_times *)(info + at + 8))->flags |= 0x40000000;
    }
    u32 mode = m_mode[head];
    m_shown[head] = m_offset[head];
    switch (mode) {
    case 1:
        flip_done(head);
        return 0;
    case 2:
        break;
    default:
        return (long)0xFFFFFFEF;
    }
    if (!m_shared) {
        crtc_wr(crtc, 0x600800, m_offset[head]);
    } else {
        rsx_wr32(0x600800, m_offset[head]);
        rsx_wr32(0x602800, m_offset[head]);
    }
    if (reg_rd((crtc + 4) << 4, 0x8C00C) == 0)
        return 0;
    m_pending[head] = 1;
    if (!crtc_active(crtc))
        return 0;
    crtc_wr_at(crtc, 0x600800, m_offset[head]);
    if (crtc_active(crtc))
        m_pending[head] = 0;
    return 0;
}
