#include "rsx_driver.h"

#define RSX_FILE "device/graph.cc"

void rsx_contexts_post(int engine, u32 mask);

void rsx_graph::destroy_ctx()
{
    if (m_ctx != 0) {
        delete m_ctx;
        m_ctx = 0;
    }
}

void rsx_graph::enable_interrupts()
{
    rsx_wr32(0x40013C, 0xFFFFFFFF);
}

__attribute__((used)) inline void rsx_graph::disable_interrupts()
{
    rsx_wr32(0x40013C, 0);
}

static inline bool graph_fifo_pending()
{
    union {
        u32 raw;
        rsx_bits<4, 4> b;
    } get;
    get.raw = rsx_rd32(0x400760);
    u32 g = get.b.f;
    union {
        u32 raw;
        rsx_bits<0, 4> b;
    } put;
    put.raw = rsx_rd32(0x400760);
    return put.b.f != g;
}

static inline bool graph_busy()
{
    return (rsx_rd32(0x400764) & 0x4000000) != 0;
}

static inline bool graph_status_busy()
{
    return (rsx_rd32(0x400700) | (rsx_rd32(0x400300) & 1)) != 0;
}

#define RSX_SPIN(cond, count, out)                      \
    do {                                                \
        u32 n_ = (count);                               \
        while (cond) {                                  \
            if (n_-- == 0)                              \
                goto out;                               \
            rsx_priority_very_low();                    \
            rsx_priority_very_low();                    \
            rsx_priority_very_low();                    \
            rsx_priority_very_low();                    \
        }                                               \
    } while (0)

void rsx_graph::wait_idle()
{
    rsx_priority_low();
    RSX_SPIN(graph_fifo_pending(), 100001, out);
    RSX_SPIN(graph_busy(), 100001, out);
    RSX_SPIN(graph_status_busy(), 100001, out);
out:
    rsx_priority_medium();
}

bool rsx_graph::is_idle()
{
    union {
        u32 raw;
        rsx_bits<4, 4> b;
    } get;
    get.raw = rsx_rd32(0x400760);
    u32 g = get.b.f;
    union {
        u32 raw;
        rsx_bits<0, 4> b;
    } put;
    put.raw = rsx_rd32(0x400760);
    int idle = put.b.f == g;
    int busy = (rsx_rd32(0x400764) >> 26) & 1;
    idle &= busy ^ 1;
    idle &= (rsx_rd32(0x400700) | (rsx_rd32(0x400300) & 1)) == 0;
    return idle;
}

template <int LO, int W> static inline void rsx_set_at(volatile u32 *p, u32 v)
{
    union {
        u32 raw;
        rsx_bits<LO, W> b;
    } u;
    __asm__ volatile("eieio");
    u.raw = *p;
    u.b.f = v;
    __asm__ volatile("eieio");
    *p = u.raw;
}

u32 rsx_graph::hold(bool on)
{
    bool v;
    if (on) {
        if (++m_holds == 0)
            return m_holds;
        v = true;
    } else {
        if (--m_holds != 0)
            return m_holds;
        v = false;
    }
    volatile u32 *p = &rsx_reg(0x407570);
    for (int i = 0; i < 4; i++, p += 2)
        rsx_set_at<27, 1>(p, v);
    return m_holds;
}

graph_ctx::~graph_ctx()
{
}

void rsx_graph::load_ctx_hw()
{
    RSX_ASSERT(m_ctx != 0, 550);
    m_ctx->load_hw();
}

static inline u32 rsx_rd32_at(u64 off, u64 i)
{
    __asm__ volatile("eieio");
    return *(volatile u32 *)(g_rsx_regs.base + i + off);
}

static inline void rsx_wr32_at(u64 off, u64 i, u32 v)
{
    __asm__ volatile("eieio");
    *(volatile u32 *)(g_rsx_regs.base + off + i) = v;
}

void rsx_graph::init_hw()
{
    rsx_wr32(0x200, rsx_rd32(0x200) & ~0x1000);
    rsx_wr32(0x200, rsx_rd32(0x200) | 0x1000);
    rsx_wr32(0x400080, rsx_rd32(0x400080) & ~1);
    load_ctx_hw();

    for (u64 i = 0; i < 15 * 16; i += 16) {
        rsx_wr32_at(0x100604, i, 0);
        rsx_wr32_at(0x400D04, i, 0);
        rsx_wr32_at(0x406904, i, 0);
        rsx_wr32_at(0x100608, i, 0);
        rsx_wr32_at(0x400D08, i, 0);
        rsx_wr32_at(0x406908, i, 0);
        rsx_wr32_at(0x100600, i, 0);
        rsx_wr32_at(0x400D00, i, 0);
        rsx_wr32_at(0x406900, i, 0);
        RSX_ASSERT(rsx_rd32_at(0x100600, i) == rsx_rd32_at(0x400D00, i), 485);
        RSX_ASSERT((rsx_rd32_at(0x100604, i) & 0xFFFFC000) ==
                   (rsx_rd32_at(0x400D04, i) & 0xFFFFC000), 486);
        RSX_ASSERT(rsx_rd32_at(0x100608, i) == rsx_rd32_at(0x400D08, i), 487);
    }

    u32 v = rsx_rd32(0x100200);
    rsx_wr32(0x400DF0, v);
    rsx_wr32(0x4069F0, v);
    v = rsx_rd32(0x100204);
    rsx_wr32(0x400DF4, v);
    rsx_wr32(0x4069F4, v);
    for (u64 r = 0x400620; r < 0x400620 + 8 * 28; r += 28)
        rsx_wr32(r, rsx_rd32(r) & ~1);
    for (u64 r = 0x400634; r < 0x400634 + 8 * 28; r += 28)
        rsx_wr32(r, rsx_rd32(r) & ~1);

    u32 units = rsx_rd32(0x1540) & 0xFF;
    u32 first;
    for (first = 0; ; first++) {
        RSX_ASSERT(first < 8, 519);
        if (units & (1 << first))
            break;
    }
    rsx_wr32(0x405000, 0);
    rsx_wr32(0x405000, (rsx_rd32(0x405000) & ~7) | (first & 7));
    rsx_wr32(0x400148, 0);
    rsx_wr32(0x40014C, 0);
    rsx_wr32(0x400150, 0);
    rsx_wr32(0x400154, 0);
    rsx_wr32(0x400158, 0);
    rsx_wr32(0x40015C, 0);
    rsx_wr32(0x401040, 0);
    rsx_wr32(0x401044, 0);
    rsx_wr32(0x401048, 0);
    rsx_wr32(0x40104C, 0);
    rsx_wr32(0x401040, 0);
    rsx_wr32(0x401080, 0);
    rsx_wr32(0x401084, 0);
    rsx_wr32(0x401088, 0);
    rsx_wr32(0x40108C, 0);
    rsx_wr32(0x401080, 0);
}

u32 rsx_graph::ctx_size()
{
    RSX_ASSERT(m_ctx != 0, 443);
    return m_ctx->size();
}

u64 rsx_graph::channel_ctx(u32 channel)
{
    RSX_ASSERT(channel < m_channels, 435);
    return m_channel_ctx[channel];
}

void rsx_graph::load_init_table()
{
    u32 count = 0;
    const u32 *table = 0;
    RSX_ASSERT(m_ctx != 0, 275);
    m_ctx->init_table(&table, &count);
    rsx_wr32(0x400324, 0);
    for (u64 i = 0; (u32)i < count; i++)
        rsx_wr32(0x400328, table[i]);
}

void rsx_graph::wait_idle_and_kick(u32 channel)
{
    rsx_priority_low();
    RSX_SPIN(graph_fifo_pending(), 100001, out);
    RSX_SPIN(graph_busy(), 100001, out);
    RSX_SPIN(graph_status_busy(), 100001, out);
out:
    rsx_priority_medium();
    if ((rsx_rd32(0x3204) & 0x1FF) == channel)
        rsx_wr32(0x400144, rsx_rd32(0x400144) | 0x80000000);
}

static inline u32 unit_count(u32 mask)
{
    u32 i;
    u32 n = 0;
    for (i = 0; i < 9; i++)
        if ((1 << i) & mask)
            n++;
    return n;
}

void rsx_graph::init_channel_ctx(u32 channel)
{
    u32 off = rsx_get_device()->m_memory->offset(m_channel_ctx[channel]);
    m_ctx->init_image(off, unit_count((rsx_rd32(0x1540) >> 8) & 0x1FF), (rsx_rd32(0x1540) >> 8) & 0x1FF);
    u32 id = m_ctx->id();
    ramin_wr32(off + m_ctx_valid, ramin_rd32(off + m_ctx_valid) | 1);
    ramin_wr32(off + m_ctx_on, 1);
    ramin_wr32(off + m_ctx_self, m_base_offset >> 4);
    ramin_wr32(off + m_ctx_id, id);
}

void rsx_graph::switch_ctx(int dir, u32 channel)
{
    rsx_memory *m = rsx_get_device()->m_memory;
    u32 off = m->offset(channel_ctx(channel));
    u32 saved = rsx_rd32(0x1588);
    rsx_wr32(0x1588, rsx_rd32(0x1588) & ~3);
    rsx_wr32(0x400334, 0);
    rsx_wr32(0x400308, 0);
    switch (dir) {
    case 0:
        rsx_wr32(0x400330, (rsx_rd32(0x400330) & 0xFF000000) | ((off >> 4) & 0xFFFFFF));
        rsx_wr32(0x400330, rsx_rd32(0x400330) | 0x1000000);
        rsx_wr32(0x400310, rsx_rd32(0x400310) | 0x40);
        break;
    default:
        RSX_ASSERT(dir == 1, 312);
    case 1:
        rsx_wr32(0x400784, off >> 4);
        rsx_wr32(0x400310, rsx_rd32(0x400310) | 0x20);
        break;
    }
    rsx_wr32(0x400304, rsx_rd32(0x400304) | 1);
    rsx_priority_low();
    {
        u32 n = 1000000;
        while (rsx_rd32(0x400300) & 1) {
            if (n-- == 0) {
                console_puts("rsx ctxsw driver timeout! please report\n");
                break;
            }
            rsx_priority_very_low();
            rsx_priority_very_low();
            rsx_priority_very_low();
            rsx_priority_very_low();
        }
    }
    rsx_priority_medium();
    rsx_wr32(0x1588, saved);
}

void rsx_graph::init_ctx_area()
{
    m_base = rsx_get_device()->m_memory->region_base(6);
    m_size = rsx_get_device()->m_memory->region_size(6);
    m_base_offset = rsx_get_device()->m_memory->offset(m_base);
    RSX_ASSERT(m_ctx != 0, 370);
    m_ctx->offsets(&m_ctx_on, &m_ctx_self, &m_ctx_pad, &m_ctx_valid, &m_ctx_id);
    m_channels = rsx_get_device()->m_channel_ids->count();
    memset_stub(m_channel_ctx, 0, sizeof m_channel_ctx);
    u32 stride = (ctx_size() + 255) & ~255;
    for (u32 i = 0; i < m_channels; i++) {
        m_channel_ctx[i] = m_base;
        if (rsx_timing() == 0)
            m_channel_ctx[i] += i * stride;
        init_channel_ctx(i);
    }
    RSX_ASSERT(m_channel_ctx[m_channels - 1] < m_base + m_size, 396);
}

void rsx_graph::init()
{
    m_holds = 0;
    graph_ctx_rsx *c = new (std::nothrow) graph_ctx_rsx;
    m_ctx = c;
    RSX_ASSERT(c != 0, 59);
    load_init_table();
    init_ctx_area();
    init_hw();
}

void rsx_graph::handle_interrupt()
{
    u32 status = rsx_rd32(0x400100);
    if (status & 0x100000) {
        u32 trap = rsx_rd32(0x400108);
        if (trap & 1)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 108, 0, 0, 0);
        if (trap & 2)
            rsx_get_device()->m_events->post(262, rsx_rd32(0x2100), 0, 0, 0, 0);
        if (trap & 8)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 125, 0, 0, 0);
        if (trap & 0x10) {
            u32 b = rsx_rd32(0x40080C);
            u32 a = rsx_rd32(0x400800);
            rsx_get_device()->m_events->post(256, rsx_rd32(0x2100), a, b, 0, 0);
        }
        if (trap & 0x20) {
            u32 b = rsx_rd32(0x400810);
            u32 a = rsx_rd32(0x400800);
            rsx_get_device()->m_events->post(257, rsx_rd32(0x2100), a, b, 0, 0);
        }
        if (trap & 0x40)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 144, 0, 0, 0);
        if (trap & 0x80) {
            u32 b = rsx_rd32(0x40100C);
            u32 a = rsx_rd32(0x401000);
            rsx_get_device()->m_events->post(264, rsx_rd32(0x2100), a, (u16)b, 0, 0);
        }
        if (trap & 0x100) {
            u32 b = rsx_rd32(0x40100C);
            u32 a = rsx_rd32(0x401004);
            rsx_get_device()->m_events->post(263, rsx_rd32(0x2100), a, (u16)b, 0, 0);
        }
        if (trap & 0x200)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 163, 0, 0, 0);
        if (trap & 0x400)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 168, 0, 0, 0);
        if (trap & 0x800)
            rsx_get_device()->m_events->post(261, rsx_rd32(0x2100), 0, 0, 0, 0);
        if (trap & 0x1000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 178, 0, 0, 0);
        if (trap & 0x2000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 183, 0, 0, 0);
        if (trap & 0x4000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 188, 0, 0, 0);
        if (trap & 0x8000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 193, 0, 0, 0);
        if (trap & 0x10000) {
            rsx_get_device()->m_events->post(258, rsx_rd32(0x2100), 0, 0, 0, 0);
            disable_interrupts();
        }
        if (trap & 0x20000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 204, 0, 0, 0);
        if (trap & 0x40000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 209, 0, 0, 0);
        if (trap & 0x400000)
            rsx_get_device()->m_events->post(259, rsx_rd32(0x2100), 0, 0, 0, 0);
        if (trap & 0x800000)
            rsx_get_device()->m_events->post(260, rsx_rd32(0x2100), 0, 0, 0, 0);
        if (trap & 0x1000000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 224, 0, 0, 0);
        if (trap & 0x2000000)
            rsx_get_device()->m_events->post(265, rsx_rd32(0x2100), 229, 0, 0, 0);
        rsx_wr32(0x400100, rsx_rd32(0x400100) | 0x100000);
    }
    if (status & 0x1000000) {
        rsx_wr32(0x400100, rsx_rd32(0x400100) | 0x1000000);
        rsx_contexts_post(8, 1 << (rsx_rd32(0x3204) & 0x1FF));
    }
}
