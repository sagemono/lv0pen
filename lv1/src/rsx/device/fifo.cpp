#include "rsx_driver.h"
#include "driver_api.h"

#define RSX_FILE "device/fifo.cc"

#define REG(o) (rsx_eieio(), *(volatile u32 *)(g_rsx_regs.base + (o)))
static inline void fifo_priority_low() { __asm__ volatile("mr 1,1"); }
static inline void fifo_priority_medium() { __asm__ volatile("mr 2,2"); }
static inline void fifo_spin()
{
    __asm__ volatile("mr 31,31\n\tmr 31,31\n\tmr 31,31\n\tmr 31,31" ::: "memory");
}

#define RAMIN(o) (*(volatile u32 *)((u64)(u32)(o) + (u64)g_rsx_ramin.base))

void rsx_fifo::reset()
{
    rsx_wr32(0x3204, (rsx_rd32(0x3204) & ~0x1FF) | 0xFF);
    rsx_wr32(0x3210, 0);
    rsx_wr32(0x3270, 0);
    rsx_wr32(0x3240, 0);
    rsx_wr32(0x3244, 0);
    rsx_wr32(0x3258, 0);
    rsx_wr32(0x2510, 0);
    rsx_wr32(0x2514, 0);
    rsx_wr32(0x2518, 0);
    rsx_wr32(0x251C, 0);
    rsx_wr32(0x2520, 0);
    rsx_wr32(0x2524, 0);
    rsx_wr32(0x2528, 0);
    rsx_wr32(0x252C, 0);
    rsx_wr32(0x2530, 0);
    rsx_wr32(0x2534, 0);
    rsx_wr32(0x2538, 0);
    rsx_wr32(0x253C, 0);
    rsx_wr32(0x2540, 0);
    rsx_wr32(0x2544, 0);
    rsx_wr32(0x2548, 0);
    rsx_wr32(0x254C, 0);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x1);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x2);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x4);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x8);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x10);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x20);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x40);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x80);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x100);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x200);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x400);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x800);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x1000);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x2000);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x4000);
    rsx_wr32(0x250C, rsx_rd32(0x250C) | 0x8000);
    rsx_wr32(0x2048, rsx_rd32(0x2048) & ~0x01000000);
    rsx_wr32(0x3228, 0);
    rsx_wr32(0x32E8, 0);
    rsx_wr32(0x2410, 0);
    rsx_wr32(0x2420, 0);
    rsx_wr32(0x221C, rsx_rd32(0x221C) & ~1);
    rsx_wr32(0x2058, 1);
    rsx_wr32(0x2500, rsx_rd32(0x2500) & ~1);
    rsx_wr32(0x3250, rsx_rd32(0x3250) & ~1);
    rsx_wr32(0x3200, rsx_rd32(0x3200) & ~1);
}

bool rsx_fifo::pause()
{
    m_paused++;
    rsx_wr32(0x2500, rsx_rd32(0x2500) & ~1);
    fifo_priority_low();
    for (u32 n = 0; (rsx_rd32(0x2500) & 0x10) && n < 1000000; n++)
        fifo_spin();
    fifo_priority_medium();
    if ((rsx_rd32(0x3200) & 1) == 0)
        return false;
    rsx_wr32(0x3200, rsx_rd32(0x3200) & ~1);
    rsx_wr32(0x3220, rsx_rd32(0x3220) & ~1);
    fifo_priority_low();
    for (u32 n = 0; n < 1000001; n++) {
        if ((rsx_rd32(0x3250) & 0x1000) == 0 && (rsx_rd32(0x3304) & 1) != 0)
            break;
        fifo_spin();
    }
    fifo_priority_medium();
    rsx_wr32(0x3250, rsx_rd32(0x3250) & ~1);
    rsx_wr32(0x3258, rsx_rd32(0x3258) & ~0x01000000);
    u32 v = rsx_rd32(0x3250);
    if (v & 0x10)
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 1);
    else if (v & 0x1000000)
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 1);
    v = rsx_rd32(0x2100);
    if (v & 1)
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 1);
    if (v & 0x100000)
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 0x100000);
    m_was_busy = (rsx_rd32(0x3220) & 0x1000) != 0;
    rsx_eieio();
    rsx_wr32(0x3220, rsx_reg(0x3220) & ~0x1000);
    rsx_wr32(0x2050, rsx_rd32(0x2050) & ~0x1000);
    fifo_priority_low();
    for (u32 n = 0; (rsx_rd32(0x3220) & 0x1000) && n < 100000; n++)
        fifo_spin();
    fifo_priority_medium();
    return true;
}

u64 rsx_fifo::user_area(u32 channel)
{
    return (u32)(channel << 12) + m_user;
}

void rsx_fifo::set_mode(u32 mode)
{
    m_mode = mode;
}

void rsx_fifo::set_param(int i, u64 v)
{
    RSX_ASSERT((u32)(i - 1) <= 2, 278);
    m_params[i] = v;
}

void rsx_fifo::set_channel_mode(u32 channel, int mode)
{
    RSX_ASSERT(channel <= 31, 255);
    rsx_wr32(0x2504, (rsx_rd32(0x2504) & ~(1 << channel)) | ((u32)(mode == 1) << channel));
}

__attribute__((used)) inline void rsx_fifo::resume()
{
    if (m_paused == 0 || --m_paused == 0) {
        rsx_wr32(0x3250, rsx_rd32(0x3250) | 1);
        rsx_wr32(0x3200, rsx_rd32(0x3200) | 1);
        rsx_wr32(0x3220, rsx_rd32(0x3220) | 1);
        if (rsx_timing() == 0 || m_mode == 1)
            rsx_wr32(0x2500, rsx_rd32(0x2500) | 1);
    }
}

u64 rsx_fifo::param(int i)
{
    RSX_ASSERT((u32)(i - 1) <= 2, 286);
    return m_params[i];
}

u64 rsx_fifo::ramht(u32 channel)
{
    RSX_ASSERT(channel < rsx_get_device()->m_channel_ids->count(), 303);
    return (u32)(channel << 12) + m_ramht;
}

u64 rsx_fifo::ramfc(u32 channel)
{
    RSX_ASSERT(rsx_get_device()->m_channel_ids != 0, 294);
    RSX_ASSERT(channel < rsx_get_device()->m_channel_ids->count(), 295);
    return (u32)(channel << 7) + m_ramfc;
}

void rsx_fifo::setup()
{
    u32 fc = rsx_get_device()->m_memory->offset(m_ramfc);
    u32 ht = rsx_get_device()->m_memory->offset(m_ramht);
    rsx_wr32(0x2230, (rsx_rd32(0x2230) & ~3) | 1);
    rsx_wr32(0x2220, (rsx_rd32(0x2220) & ~0x1FFF) | ((fc >> 16) & 0x1FFF));
    union {
        u32 raw;
        rsx_bits<16, 8> b;
    } r2220;
    r2220.raw = rsx_rd32(0x2220);
    r2220.b.f = 0;
    rsx_wr32(0x2220, r2220.raw | (ht & 0xFF0000));
    m_ramro = rsx_get_device()->m_memory->region_base(3);
    m_ramro_size = rsx_get_device()->m_memory->region_size(3);
    RSX_ASSERT(m_ramro_size > 0x1FF, 131);
    rsx_wr32(0x2218, rsx_rd32(0x2218) & ~0x10000);
    u32 ro = rsx_get_device()->m_memory->offset(m_ramro);
    rsx_wr32(0x2218, (rsx_rd32(0x2218) & ~0x1FE) | 2 * (u8)(ro >> 9));
    for (u32 i = 0; i <= 508; i += 4)
        RAMIN(i + rsx_get_device()->m_memory->offset(m_ramro)) = 0xFADEFADE;
    set_param(1, 128);
    set_param(2, 128);
    set_param(3, 8);
    rsx_wr32(0x2140, 0);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 1);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 1);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x10);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x100);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x1000);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x10000);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x40000);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x80000);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x100000);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x200000);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x400000);
    rsx_wr32(0x2140, rsx_rd32(0x2140) | 0x1000000);
    reset();
}

void rsx_fifo::load_channel(u32 channel)
{
    u32 fc = rsx_get_device()->m_memory->offset(ramfc(channel));
    u32 at = rsx_get_device()->m_memory->offset(ramht(channel));
    rsx_wr32(0x3204, (rsx_rd32(0x3204) & ~0x1FF) | (channel & 0x1FF));
    volatile u32 *c = (volatile u32 *)((u64)fc + (u64)g_rsx_ramin.base);
    rsx_wr32(0x3240, (c[0] >> 2) & 0xFFFFFFF);
    rsx_wr32(0x3244, (c[1] >> 2) & 0xFFFFFFF);
    rsx_wr32(0x3248, c[2]);
    rsx_wr32(0x322C, c[3] & 0xFFFFFF);
    rsx_wr32(0x32A0, (c[4] >> 2) & 0x1FF);
    rsx_wr32(0x3228, (c[5] >> 2) & 0x1FF);
    u32 v = c[6];
    rsx_wr32(0x2058, (rsx_rd32(0x2058) & ~0x10000000) | ((u32)((v & 0x10000000) != 0) << 28));
    rsx_wr32(0x2058, (rsx_rd32(0x2058) & ~0x20000000) | ((u32)((v & 0x20000000) != 0) << 29));
    rsx_wr32(0x3224, v);
    rsx_wr32(0x3280, c[7]);
    rsx_wr32(0x3254, c[8] & 7);
    rsx_wr32(0x3268, c[9]);
    rsx_wr32(0x3264, c[10]);
    rsx_wr32(0x3260, c[11] & 0x7FFFFFFF);
    rsx_wr32(0x326C, c[12] & 1);
    rsx_wr32(0x324C, (c[13] >> 2) & 0xFFFFFFF);
    __asm__ volatile("eieio");
    rsx_wr32(0x32E0, c[14] & 0xFFFFFF);
    rsx_wr32(0x32E4, c[16]);
    u32 w17 = c[17];
    rsx_wr32(0x32E8, (rsx_rd32(0x32E8) & 0x80000000) | (w17 & 0x7FFFFFFF));
    w17 = c[17];
    rsx_wr32(0x32E8, (rsx_rd32(0x32E8) & ~0x80000000) | (w17 & 0));
    rsx_wr32(0x2088, c[19]);
    rsx_wr32(0x3300, c[20] & 3);
    for (u32 i = 0; i < 512; i++) {
        rsx_wr32(0x90000 + 8 * i, *(volatile u32 *)((u64)g_rsx_ramin.base + (u32)(at + 8 * i)));
        rsx_wr32(0x90000 + 8 * i + 4, *(volatile u32 *)((u64)g_rsx_ramin.base + (u32)(at + 8 * i + 4)));
    }
}

void rsx_fifo::disable_channel(u32 channel)
{
    rsx_get_device()->m_fifo->pause();
    if ((rsx_rd32(0x3204) & 0x1FF) == channel) {
        rsx_wr32(0x3204, (rsx_rd32(0x3204) & ~0x1FF) | 0xFF);
        rsx_wr32(0x3230, rsx_rd32(0x3230) & ~0x80000000);
    }
    set_channel_mode(channel, 2);
    rsx_wr32(0x2510, rsx_rd32(0x2510) & ~(1 << channel));
    rsx_wr32(0x2510, rsx_rd32(0x2510) & ~(1 << channel));
    rsx_get_device()->m_fifo->resume();
}

void rsx_fifo::enable_channel(u32 channel)
{
    RSX_ASSERT(channel <= 31, 767);
    rsx_get_device()->m_fifo->pause();
    set_channel_mode(channel, 1);
    u32 cur = rsx_rd32(0x3204) & 0x1FF;
    if (cur == 255) {
        rsx_wr32(0x2040, cur);
        rsx_wr32(0x2054, 0x21000002);
        int t = rsx_timing();
        rsx_wr32(0x2044, ((t == 0) << 24) + 0x2001FFFF);
        rsx_wr32(0x3204, (rsx_rd32(0x3204) & ~0x1FF) | (channel & 0x1FF));
        rsx_wr32(0x3204, rsx_rd32(0x3204) | 0x10000);
        rsx_wr32(0x3244, 0);
        rsx_wr32(0x3240, 0);
        rsx_wr32(0x3210, 0);
        rsx_wr32(0x3270, 0);
        load_channel(channel);
        rsx_wr32(0x3230, rsx_rd32(0x3230) & ~0x80000000);
    }
    rsx_get_device()->m_fifo->resume();
}

u32 rsx_fifo::handle_interrupt()
{
    u32 pending = rsx_rd32(0x2100);
    rsx_get_device()->m_fifo->pause();
    u32 get = rsx_rd32(0x3270);
    u32 at = (2 * get) & 0xFF8;
    __asm__ volatile("eieio");
    u32 addr = *(volatile u32 *)(g_rsx_regs.base + at + 0x90000);
    __asm__ volatile("eieio");
    u32 data = *(volatile u32 *)(g_rsx_regs.base + at + 0x90004);
    bool done = false;
    if (pending & 1) {
        u32 state = rsx_rd32(0x3250);
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 1);
        if (state & 0x100) {
            union {
                u32 raw;
                rsx_bits<0, 9> b;
            } cur;
            cur.raw = rsx_rd32(0x3204) & 0x1FF;
            u32 handle = RAMIN((16 * rsx_rd32(0x3258)) & 0xFFFFFF0);
            int result = 0;
            if (!sw_class::dispatch(cur.b.f, handle, (u16)addr >> 13, addr & 0xFFC, data, &result))
                rsx_wr32(0x2140, 0);
            else {
                rsx_wr32(0x3258, 0);
                (void)rsx_rd32(0x3210);
                RSX_ASSERT(get != rsx_rd32(0x3210), 497);
                rsx_wr32(0x3270, get + 4);
            }
            done = result != 0;
        } else if (state & 0x10) {
            switch (addr) {
            case 388:
            case 392:
            case 404: {
                u32 head = (u8)data >> 4;
                u32 id, bit;
                rsx_flip_owner(head, &id, &bit);
                rsx_context *c = rsx_context_find(id);
                context_dma *d = c ? c->buffer_dma(head, bit) : 0;
                u32 units = ~0U;
                if (d) {
                    u64 inst = d->instance();
                    u32 off = rsx_get_device()->m_memory->offset(inst);
                    units = rsx_get_device()->m_memory->units(off);
                }
                if (units != ~0U)
                    rsx_wr32(0x3258, units | 0x1000000);
                else
                    rsx_get_device()->m_events->post(3, pending, 541, 0, 0, 0);
                break;
            }
            }
        }
    }
    if (pending & 0x10) {
        for (;;) {
            u32 put = rsx_rd32(0x2420);
            if (put == rsx_rd32(0x2410))
                break;
            rsx_wr32(0x2420, (put + 8) & 0x1F8);
        }
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 0x10);
    }
    if ((pending & 0x1000) && (rsx_rd32(0x2100) & 0x40000) == 0) {
        rsx_get_device()->m_events->post(1, pending, 0, 0, 0, 0);
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 0x1000);
        done = true;
    }
    if (pending & 0x100000)
        rsx_wr32(0x2100, rsx_rd32(0x2100) | 0x100000);
    if (pending & 0x200000)
        rsx_get_device()->m_events->post(2, pending, 736, 0, 0, 0);
    if (pending & 0x400000)
        rsx_get_device()->m_events->post(2, pending, 741, 0, 0, 0);
    if (pending & 0x1000000)
        rsx_get_device()->m_events->post(2, pending, 746, 0, 0, 0);
    if (done)
        return true;
    rsx_get_device()->m_fifo->resume();
    return true;
}

static inline void rsx_fifo_fill(rsx_fifo *f, u32 fc, u32 ht)
{
    for (u32 i = 0; i < f->m_ramfc_size; i += 4)
        *(volatile u32 *)((u64)(fc + i) + (u64)g_rsx_ramin.base) = 0xDEADBEEF;
    for (u32 i = 0; i < f->m_ramht_size; i += 4)
        *(volatile u32 *)((u64)(ht + i) + (u64)g_rsx_ramin.base) = 0x12345678;
}

void rsx_fifo::init()
{
    m_was_busy = 0;
    m_paused = 0;
    m_ramfc = rsx_get_device()->m_memory->region_base(4);
    m_ramht = rsx_get_device()->m_memory->region_base(5);
    m_ramfc_size = rsx_get_device()->m_memory->region_size(4);
    m_ramht_size = rsx_get_device()->m_memory->region_size(5);
    u32 fc = rsx_get_device()->m_memory->offset(m_ramfc);
    u32 ht = rsx_get_device()->m_memory->offset(m_ramht);
    rsx_fifo_fill(this, fc, ht);
    m_user_base = rsx_get_device()->m_bus->regs_base() + 0xC00000;
    m_user_size = 0x20000;
    if (map_partition_physical((u32)rsx_get_device()->m_id, m_user_base, 12, m_user_size, &m_user) != 0)
        RSX_ASSERT(0, 77);
    m_mode = 1;
    setup();
}

void rsx_fifo::set_instance(u32 channel, u32 address)
{
    u64 units = rsx_get_device()->m_memory->units(address);
    if ((rsx_rd32(0x3204) & 0x1FF) == channel) {
        rsx_wr32(0x32E0, units);
        rsx_eieio();
        return;
    }
    u32 at = rsx_get_device()->m_memory->offset(ramfc(channel));
    volatile u32 *p = (volatile u32 *)(g_rsx_ramin.base + at + 56);
    *p = (*p & 0xFF000000) | (units & 0xFFFFFF);
}

void rsx_fifo::fini()
{
    rsx_wr32(0x2220, rsx_rd32(0x2220) & ~0x1FFF);
    rsx_wr32(0x2220, rsx_rd32(0x2220) & ~0xFF0000);
    rsx_wr32(0x2218, rsx_rd32(0x2218) & ~0x10000);
    rsx_wr32(0x2218, rsx_rd32(0x2218) & ~0x1FE);
    rsx_wr32(0x2140, 0);
    unmap_partition_physical((u32)rsx_get_device()->m_id, m_user);
    m_user_base = 0;
    m_user = 0;
    m_user_size = 0;
    u32 fc = rsx_get_device()->m_memory->offset(m_ramfc);
    u32 ht = rsx_get_device()->m_memory->offset(m_ramht);
    rsx_fifo_fill(this, fc, ht);
}
