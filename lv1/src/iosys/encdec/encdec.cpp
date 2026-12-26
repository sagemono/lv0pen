#define ENCDEC_UNIT
#include "iosys_encdec.h"
#include "console.h"
#include "cellos_std.h"
#include "ppe_context.h"
#include "unit_counter.h"

static second_unit s_second_unit;

static const u32 SB_VALID = 0x80000000;

extern const u8 encdec_sha1_init[20];

static inline void clear_pair(encdec_desc *d)
{
    u32 *w = (u32 *)d;
    w[0] = 0; w[15] = 0; w[1] = 0; w[2] = 0; w[3] = 0; w[4] = 0; w[5] = 0; w[6] = 0;
    w[7] = 0; w[8] = 0; w[9] = 0; w[10] = 0; w[11] = 0; w[12] = 0; w[13] = 0; w[14] = 0;
}

static inline void kick(encdec *e)
{
    u64 base = e->m_dma->m_ea;
    *encdec_reg(base, 0) = e->m_ring_sb;
    volatile u32 *ctl = encdec_reg(base, 4);
    *ctl = (*ctl | 0x10) & ~1u;
}

void encdec::clear_kgen()
{
    *encdec_reg(m_kgen->m_ea, 160) |= 2;
    encdec_eieio();
}

u32 encdec::test_mode()
{
    u32 v = *encdec_reg(m_dma->m_ea, 512);
    if (v != 0 && g_encdec_debug > 0)
        console_puts("########## Test Mode Found ##########\n");
    return v;
}

void encdec::add_xts(u32 *n, int dir, u32 src, u32 dst, u32 len, u8 key)
{
    __builtin_memset(&m_ring[*n], 0, sizeof(encdec_desc));
    encdec_desc *ring = m_ring;
    ring[*n].src = src | SB_VALID;
    ring[*n].dst = dst | SB_VALID;
    ring[*n].src_len = ring[*n].dst_len = len;
    ring[*n].next = (m_ring_sb + (*n + 1) * sizeof(encdec_desc)) | SB_VALID;
    ring[*n].pad14 = 0;
    encdec_desc *e = &ring[*n];
    *n = *n + 1;
    e->cmd = (key & 0xF) | (dir == 0 ? 0x5A00 : 0x5200);
    e->flags = 0x8000;
}

void encdec::add_iv(u32 *n, u32 sector, u32 count, u64, u8 key)
{
    for (u32 i = 0; i < count; i++) {
        u8 *iv = m_iv + 16 * (u64)i;
        iv[4] = 0; iv[5] = 0; iv[6] = 0; iv[7] = 0; iv[8] = 0; iv[9] = 0;
        iv[10] = 0; iv[11] = 0; iv[12] = 0; iv[13] = 0; iv[14] = 0; iv[15] = 0;
        iv[0] = sector;
        iv[1] = sector >> 8;
        iv[2] = sector >> 16;
        iv[3] = sector >> 24;
        sector++;
    }
    encdec_desc *ring = m_ring;
    encdec_desc *d = &ring[*n];
    u32 a = m_iv_sb | SB_VALID;
    d->src = a;
    d->dst = a;
    ring[*n].src_len = ring[*n].dst_len = 16 * count;
    ring[*n].next = (m_ring_sb + (*n + 1) * sizeof(encdec_desc)) | SB_VALID;
    ring[*n].pad14 = 0;
    encdec_desc *e = &ring[*n];
    *n = *n + 1;
    e->cmd = (key & 0xF) | 0x5200;
    e->flags = 0x8000;
}

u32 encdec::interrupt_reason(encdec *, encdec_context *ctx)
{
    volatile encdec_context *c = ctx;
    u32 v = *encdec_reg(c->device->m_dma->m_ea, 256);
    *encdec_reg(c->device->m_dma->m_ea, 256) = v;
    (void)*encdec_reg(c->device->m_dma->m_ea, 256);
    encdec_eieio();
    c->status = (v & 2) ? 0 : -1;
    if (g_encdec_debug > 0) {
        console_puts("EncDec Interrupt Reason:");
        put_long(v);
        console_puts(" ret:");
        put_long((int)c->status);
        console_puts("\n");
    }
    (void)c->status;
    return v;
}

int encdec::create_region_104(u64 addr, u64 size)
{
    return m_bus->map_reserved(size, &addr, &m_region68, 12, 0xE000000000000000UL);
}

int encdec::create_region_88(u64 addr, u64 size)
{
    return m_bus->map_reserved(size, &addr, &m_region58, 12, 0xE000000000000000UL);
}

int encdec::setup()
{
    u64 addr = 0;
    m_bus = get_ioif()->device(m_index);
    if (m_bus->map_mmio_slot_locked(0, &m_regs0, 0) != 0)
        return -2;
    if (m_bus->map_mmio_slot_locked(1, &m_dma, 0) != 0)
        return -2;
    if (m_bus->map_mmio_slot_locked(2, &m_kgen, 0) != 0)
        return -2;
    addr = 0;
    if (m_bus->map_reserved(0x10000, &addr, &m_ring_region, 12, 0xE000000000000000UL) != 0)
        return -4;
    m_ring = (encdec_desc *)addr;
    m_ring_sb = m_bus->iosys_device::bus_address(addr);
    addr = 0;
    if (m_bus->map_reserved(0x4000, &addr, &m_buf_region, 12, 0xE000000000000000UL) != 0)
        return -4;
    m_buf = (u64 *)addr;
    m_buf_sb = m_bus->iosys_device::bus_address(addr);
    addr = 0;
    if (m_bus->map_reserved(0x1000, &addr, &m_work_region, 12, 0xE000000000000000UL) != 0)
        return -4;
    m_work = (u8 *)addr;
    m_work_sb = m_bus->iosys_device::bus_address(addr);
    if (m_bus->request_irq((long (*)(void *))interrupt, m_ctx, 5, &m_irq) < 0)
        return -2;
    m_iv = (u8 *)m_buf;
    m_iv_sb = m_buf_sb;
    return 0;
}

int encdec::interrupt(encdec_context *ctx)
{
    __asm__ volatile("lwsync" ::: "memory");
    if (ctx->timer_armed != 0) {
        timer_list_remove(ctx->timer_list, ctx->timer);
        ctx->timer_armed = 0;
    }
    if (interrupt_reason(ctx->device, ctx) != 0)
        encdec_driver::complete(ctx->driver, ctx);
    __asm__ volatile("lwsync" ::: "memory");
    return 0;
}

void encdec::print(const char *s)
{
    serial_write(s, strlen(s));
}

encdec::~encdec()
{
    sw_timer_fini(m_timer);
}

encdec::encdec(u64 id, u32 index, encdec_context *ctx)
{
    m_id = id;
    m_index = index;
    sw_timer_init(m_timer, 0, (void (*)())timeout_handler, &ctx);
    m_ctx = ctx;
    ctx->timer = m_timer;
    ctx->timer_armed = 0;
}

void encdec::set_key_index(u32 index)
{
    *encdec_reg(m_dma->m_ea, 132) = index;
    encdec_eieio();
}

void encdec::set_kgen_seed(const u32 *v)
{
    u64 base = m_kgen->m_ea;
    *encdec_reg(base, 32) = v[0];
    *encdec_reg(base, 36) = v[1];
    *encdec_reg(base, 40) = v[2];
    *encdec_reg(base, 44) = v[3];
    *encdec_reg(base, 48) = v[4];
    *encdec_reg(base, 52) = v[5];
    *encdec_reg(base, 56) = v[6];
    *encdec_reg(base, 60) = v[7];
    encdec_eieio();
}

void encdec::set_kgen_key(const u32 *v)
{
    u64 base = m_kgen->m_ea;
    *encdec_reg(base, 0) = v[0];
    *encdec_reg(base, 4) = v[1];
    *encdec_reg(base, 8) = v[2];
    *encdec_reg(base, 12) = v[3];
    *encdec_reg(base, 16) = v[4];
    *encdec_reg(base, 20) = v[5];
    *encdec_reg(base, 24) = v[6];
    *encdec_reg(base, 28) = v[7];
    encdec_eieio();
}

void encdec::set_kgen_iv(const u32 *v)
{
    u64 base = m_kgen->m_ea;
    *encdec_reg(base, 128) = v[0];
    *encdec_reg(base, 132) = v[1];
    *encdec_reg(base, 136) = v[2];
    *encdec_reg(base, 140) = v[3];
    encdec_eieio();
}

void encdec::clear_interrupts()
{
    *encdec_reg(m_dma->m_ea, 260) = -1;
    encdec_eieio();
}

u32 encdec::key_index()
{
    return *encdec_reg(m_dma->m_ea, 132);
}

void encdec::terminate(u32 n)
{
    encdec_desc *d = &m_ring[n];
    __builtin_memset(d, 0, sizeof *d);
    d = &m_ring[n];
    u64 base = m_dma->m_ea;
    d->src = m_work_sb | SB_VALID;
    d->src_len = 512;
    volatile u32 *ctl = encdec_reg(base, 4);
    d->dst = m_work_sb | SB_VALID;
    d->dst_len = 512;
    d->pad14 = 0;
    d->next = 0;
    *encdec_reg(base, 0) = m_ring_sb;
    d->cmd = 0x5A01;
    d->flags = 0xA000;
    u32 c = *ctl | 0x10;
    *ctl = c & ~1u;
}

int encdec::edec_ss(u32 buf, int ss, int enc, u64 count, u32 secsize, u8 key, u32 lbn)
{
    encdec_desc *ring;
    u64 last;
    if (ss != 0) {
        memset_stub(m_ring, 0, (count + 1) * 64);
        u32 n = 0;
        u8 k = key & 0xF;
        ring = m_ring;
        if ((u32)count != 0) {
            u64 *b = m_buf;
            u32 i = 0;
            for (u32 c = (u32)count; c != 0; c--) {
                encdec_desc *d = &ring[i];
                d->src = (m_buf_sb + 8 * i) | SB_VALID;
                d->src_len = 16;
                d->dst_len = 0;
                d->dst = 0;
                d->next = (m_ring_sb + 32 * (i + 1)) | SB_VALID;
                b[i] = 0;
                b[i + 1] = lbn;
                d->pad14 = 0;
                d->flags = 0x8000;
                d->cmd = enc ? 0x4C00 : 0x4400;
                encdec_desc *p = &ring[i + 1];
                p->src = buf | SB_VALID;
                p->dst = buf | SB_VALID;
                p->src_len = secsize;
                p->dst_len = secsize;
                p->pad14 = 0;
                p->next = (m_ring_sb + 32 * (i + 2)) | SB_VALID;
                p->flags = 0x8000;
                p->cmd = (enc ? 0x4A00 : 0x4200) | k;
                buf += secsize;
                i += 2;
                n = i;
            }
        }
        encdec_desc *d = &ring[n];
        d->src = m_buf_sb | SB_VALID;
        d->src_len = 16;
        d->dst_len = 0;
        d->dst = 0;
        d->pad14 = 0;
        d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
        encdec_desc *p = &ring[n + 1];
        p->src_len = 64;
        d->flags = 0x8000;
        p->src = m_work_sb | SB_VALID;
        p->dst_len = 64;
        d->cmd = 0x4C00;
        p->dst = m_work_sb | SB_VALID;
        p->cmd = k | 0x4A00;
        p->pad14 = 0;
        p->flags = 0x8000;
        last = n + 1;
    } else {
        if ((secsize & 0x3F) != 0)
            return -1;
        u8 *h = (u8 *)m_buf;
        u64 out = buf + (int)count * (long)(int)secsize;
        memset_stub(h, 0, 160);
        for (int i = 0; i < 20; i++)
            h[i] = encdec_sha1_init[i];
        *(u64 *)(h + 152) = 512;
        *(u64 *)(h + 88) = 8 * secsize;
        *(u64 *)(h + 96) = 0x8000000000000000UL;
        *(u64 *)(h + 32) = 0x8000000000000000UL;
        memset_stub(m_ring, 0, 96 * ((u32)count + 1));
        ring = m_ring;
        u32 n = 0;
        for (u32 c = (u32)count; c != 0; c--) {
            encdec_desc *d = &ring[n];
            d->src = m_buf_sb | SB_VALID;
            d->src_len = 20;
            d->dst_len = 0;
            d->dst = 0;
            d->pad14 = 0;
            d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
            encdec_desc *p = &ring[n + 1];
            p->src = buf | SB_VALID;
            p->src_len = secsize;
            p->dst_len = 0;
            p->dst = 0;
            p->pad14 = 0;
            p->next = (m_ring_sb + 32 * (n + 2)) | SB_VALID;
            encdec_desc *q = &ring[n + 2];
            q->dst = out | SB_VALID;
            q->src_len = 64;
            q->src = (m_buf_sb + 32) | SB_VALID;
            q->dst_len = 20;
            d->cmd = 0xA400;
            d->flags = 0x8000;
            p->cmd = 0xA000;
            p->flags = 0x8000;
            q->cmd = 0xA200;
            n += 3;
            q->next = (m_ring_sb + 32 * n) | SB_VALID;
            q->pad14 = 0;
            buf += secsize;
            q->flags = 0x8000;
            out += 32;
        }
        encdec_desc *d = &ring[n];
        d->src = m_buf_sb | SB_VALID;
        d->src_len = 20;
        d->dst_len = 0;
        d->dst = 0;
        d->pad14 = 0;
        d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
        encdec_desc *p = &ring[n + 1];
        p->src_len = 64;
        p->dst_len = 0;
        p->src = m_work_sb | SB_VALID;
        p->dst = 0;
        p->pad14 = 0;
        d->flags = 0x8000;
        p->flags = 0x8000;
        p->next = (m_ring_sb + 32 * (n + 2)) | SB_VALID;
        encdec_desc *q = &ring[n + 2];
        q->src_len = 64;
        d->cmd = 0xA400;
        q->src = (m_buf_sb + 96) | SB_VALID;
        q->dst_len = 20;
        p->cmd = 0xA000;
        q->dst = m_work_sb | SB_VALID;
        q->cmd = 0xA200;
        q->pad14 = 0;
        q->flags = 0x8000;
        last = n + 2;
    }
    encdec_desc *l = &ring[last];
    l->next = 0;
    u16 f = l->flags;
    kick(this);
    l->flags = f | 0x2000;
    return 0;
}

void encdec::kgen_flash(u32 src, u32 src_len, u32 dst, u32 dst_len)
{
    __builtin_memset(m_ring, 0, 64);
    m_ring[0].src = src | SB_VALID;
    m_ring[0].src_len = src_len;
    m_ring[0].next = (m_ring_sb + 32) | SB_VALID;
    m_ring[1].src = dst | SB_VALID;
    m_ring[1].src_len = dst_len;
    m_ring[1].dst_len = 32;
    m_ring[0].cmd = 0x400;
    m_ring[0].flags = 0x4000;
    m_ring[1].flags = 0x4000;
    m_ring[1].cmd = 0;
    kick(this);
}

int encdec::edec_xts(u32 buf, int enc, u64 count, u32 secsize, u8 key, u32 lbn)
{
    memset_stub(m_ring, 0, (count + 1) * 64);
    encdec_desc *ring = m_ring;
    u8 k = key & 0xF;
    u32 n = 0;
    if (count != 0) {
        u64 *b = m_buf;
        u32 j = 0;
        for (u64 c = count; c != 0; c--) {
            encdec_desc *d = &ring[n];
            d->src = (m_buf_sb + 16 * j) | SB_VALID;
            d->src_len = 16;
            d->dst_len = 0;
            d->dst = 0;
            d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
            b[n] = 0;
            b[n + 1] = lbn + j;
            d->pad14 = 0;
            d->flags = 0x8000;
            d->cmd = enc ? 0x4C00 : 0x4400;
            encdec_desc *p = &ring[n + 1];
            p->src = buf | SB_VALID;
            p->dst = buf | SB_VALID;
            p->src_len = secsize;
            p->dst_len = secsize;
            p->pad14 = 0;
            p->next = (m_ring_sb + 32 * (n + 2)) | SB_VALID;
            p->flags = 0x8000;
            p->cmd = (enc ? 0x4A00 : 0x4200) | k;
            j++;
            n += 2;
            buf += secsize;
        }
    }
    encdec_desc *d = &ring[n];
    d->src = m_buf_sb | SB_VALID;
    d->src_len = 16;
    d->dst_len = 0;
    d->dst = 0;
    d->pad14 = 0;
    d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
    encdec_desc *p = &ring[n + 1];
    p->src_len = 64;
    p->src = m_work_sb | SB_VALID;
    p->dst = m_work_sb | SB_VALID;
    p->dst_len = 64;
    p->next = 0;
    p->pad14 = 0;
    u64 base = m_dma->m_ea;
    *encdec_reg(base, 0) = m_ring_sb;
    volatile u32 *ctl = encdec_reg(base, 4);
    u32 c = *ctl | 0x10;
    d->cmd = 0x4C00;
    p->cmd = k | 0x4A00;
    *ctl = c & ~1u;
    d->flags = 0x8000;
    p->flags = 0xA000;
    return 0;
}

void encdec::read_kgen_out1(u32 *v)
{
    encdec_eieio();
    u64 base = m_kgen->m_ea;
    v[0] = *encdec_reg(base, 96);
    v[1] = *encdec_reg(base, 100);
    v[2] = *encdec_reg(base, 104);
    v[3] = *encdec_reg(base, 108);
    v[4] = *encdec_reg(base, 112);
    v[5] = *encdec_reg(base, 116);
    v[6] = *encdec_reg(base, 120);
    v[7] = *encdec_reg(base, 124);
    encdec_eieio();
}

void encdec::read_kgen_out0(u32 *v)
{
    encdec_eieio();
    u64 base = m_kgen->m_ea;
    v[0] = *encdec_reg(base, 64);
    v[1] = *encdec_reg(base, 68);
    v[2] = *encdec_reg(base, 72);
    v[3] = *encdec_reg(base, 76);
    v[4] = *encdec_reg(base, 80);
    v[5] = *encdec_reg(base, 84);
    v[6] = *encdec_reg(base, 88);
    v[7] = *encdec_reg(base, 92);
    encdec_eieio();
}

void encdec::timeout_handler(encdec_context **ctx)
{
    (*(encdec_context *)ctx).timer_armed = 0;
    __asm__ volatile("lwsync" ::: "memory");
    if (g_encdec_debug >= 0)
        console_puts("##### Encdec timeout_handler called ######\n");
}

void encdec::set_stg_ss(u32 dir, u32 usr, u64 ss, u32 io_count, u32 lbn, u32 num,
                        u32 secsize, u32 key)
{
    if (g_encdec_debug > 0) {
        console_puts("SetStgSsEncdec ENC OR DEC:");
        put_long(dir);
        console_puts(" lbn:");
        put_long(lbn);
        console_puts(" num:");
        put_long(num);
        console_puts(" secsize:");
        put_long(secsize);
        console_puts(" key:");
        put_long(key);
        console_puts(" usr_sb_addr:");
        put_long(usr);
        console_puts(" ss_sb_addr:");
        put_long(ss);
        console_puts(" ss_io_count:");
        put_long(io_count);
        console_puts("\n");
    }
    encdec_desc *ring = m_ring;
    u32 n = 0;
    for (u32 i = 0; i < num; i++) {
        clear_pair(&ring[n]);
        ring = m_ring;
        encdec_desc *d = &ring[n];
        encdec_desc *p = &ring[n + 1];
        d->src = (m_buf_sb + 16 * i) | SB_VALID;
        d->src_len = 16;
        d->dst = 0;
        d->dst_len = 0;
        d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
        m_buf[n] = 0;
        d->pad14 = 0;
        m_buf[n + 1] = lbn + i;
        d->flags = 0x8000;
        if (dir != 0) {
            p->src = usr | SB_VALID;
            d->cmd = 0x4400;
            p->dst = secsize * (i % io_count) + ss;
        } else {
            p->dst = usr | SB_VALID;
            d->cmd = 0x4C00;
            p->src = secsize * (i % io_count) + ss;
        }
        p->src_len = secsize;
        p->dst_len = secsize;
        p->flags = 0x8000;
        p->pad14 = 0;
        n += 2;
        p->next = (m_ring_sb + 32 * n) | SB_VALID;
        p->cmd = (dir != 0 ? 0x4200 : 0x4A00) | (key & 0xF);
        usr += secsize;
    }
    u32 last;
    if (dir == 0) {
        encdec_desc *d = &ring[n];
        clear_pair(d);
        ring = m_ring;
        d = &ring[n];
        encdec_desc *p = &ring[n + 1];
        d->src = m_buf_sb | SB_VALID;
        d->dst_len = 0;
        d->src_len = 16;
        d->dst = 0;
        d->pad14 = 0;
        d->flags = 0x8000;
        d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
        p->src_len = 512;
        p->src = m_work_sb | SB_VALID;
        p->dst_len = 512;
        d->cmd = 0x4C00;
        p->dst = m_work_sb | SB_VALID;
        p->pad14 = 0;
        p->cmd = (key & 0xF) | 0x4A00;
        p->flags = 0x8000;
        last = n + 1;
    } else {
        last = n != 0 ? n - 1 : 0;
    }
    encdec_desc *l = &ring[last];
    l->next = 0;
    u16 f = l->flags | 0x2000;
    kick(this);
    l->flags = f;
}

void encdec::set_stg_ss_dbuf(u32 dir, u32 usr, u32 sp, u32 lbn, u32 num, u32 secsize,
                             u32 key)
{
    if (g_encdec_debug > 0) {
        console_puts("SetStgSsDbufEncdec ENC OR DEC:");
        put_long(dir);
        console_puts(" lbn:");
        put_long(lbn);
        console_puts(" num:");
        put_long(num);
        console_puts(" secsize:");
        put_long(secsize);
        console_puts(" key:");
        put_long(key);
        console_puts(" usr_sb_addr:");
        put_long(usr);
        console_puts(" sp_sb_addr:");
        put_long(sp);
        console_puts("\n");
    }
    encdec_desc *ring = m_ring;
    u32 n = 0;
    for (u32 i = 0; i < num; i++) {
        clear_pair(&ring[n]);
        ring = m_ring;
        encdec_desc *d = &ring[n];
        encdec_desc *p = &ring[n + 1];
        d->src = (m_buf_sb + 16 * i) | SB_VALID;
        d->src_len = 16;
        d->dst = 0;
        d->dst_len = 0;
        d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
        m_buf[n] = 0;
        m_buf[n + 1] = i + lbn;
        d->pad14 = 0;
        d->flags = 0x8000;
        if (dir != 0) {
            p->dst = usr | SB_VALID;
            d->cmd = 0x4400;
            p->src = sp;
        } else {
            p->dst = sp;
            d->cmd = 0x4C00;
            p->src = usr | SB_VALID;
        }
        p->src_len = secsize;
        p->dst_len = secsize;
        p->flags = 0x8000;
        p->pad14 = 0;
        n += 2;
        p->next = (m_ring_sb + 32 * n) | SB_VALID;
        p->cmd = (dir != 0 ? 0x4200 : 0x4A00) | (key & 0xF);
        usr += secsize;
        sp += secsize;
    }
    encdec_desc *d = &ring[n];
    clear_pair(d);
    ring = m_ring;
    d = &ring[n];
    encdec_desc *p = &ring[n + 1];
    d->src = m_buf_sb | SB_VALID;
    d->src_len = 16;
    d->dst_len = 0;
    d->dst = 0;
    d->pad14 = 0;
    d->cmd = 0x4C00;
    d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
    p->src_len = 512;
    d->flags = 0x8000;
    p->src = m_work_sb | SB_VALID;
    p->dst_len = 512;
    p->dst = m_work_sb | SB_VALID;
    p->pad14 = 0;
    p->next = 0;
    p->flags = 0xA000;
    p->cmd = (key & 0xF) | 0x4A00;
    kick(this);
}

void encdec::set_stg_ss_dbuf2(u32 dir, u32 usr, u32 buf, u32 lbn, u32 num, u32 secsize,
                              u32 key)
{
    if (g_encdec_debug > 0) {
        console_puts("SetStgSsDbufEncdec ENC OR DEC:");
        put_long(dir);
        console_puts(" lbn:");
        put_long(lbn);
        console_puts(" num:");
        put_long(num);
        console_puts(" secsize:");
        put_long(secsize);
        console_puts(" key:");
        put_long(key);
        console_puts(" usr_sb_addr:");
        put_long(usr);
        console_puts(" buf_sb_addr:");
        put_long(buf);
        console_puts("\n");
    }
    encdec_desc *ring = m_ring;
    u32 n = 0;
    for (u32 i = 0; i < num; i++) {
        clear_pair(&ring[n]);
        ring = m_ring;
        encdec_desc *d = &ring[n];
        encdec_desc *p = &ring[n + 1];
        d->src = (m_buf_sb + 16 * i) | SB_VALID;
        d->src_len = 16;
        d->dst = 0;
        d->dst_len = 0;
        d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
        m_buf[n] = 0;
        m_buf[n + 1] = i + lbn;
        d->pad14 = 0;
        d->flags = 0x8000;
        if (dir == 0) {
            p->dst = usr | SB_VALID;
            d->cmd = 0x4C00;
            p->src = buf | SB_VALID;
        } else {
            p->dst = buf | SB_VALID;
            d->cmd = 0x4400;
            p->src = usr | SB_VALID;
        }
        p->src_len = secsize;
        p->dst_len = secsize;
        p->flags = 0x8000;
        p->pad14 = 0;
        n += 2;
        p->next = (m_ring_sb + 32 * n) | SB_VALID;
        p->cmd = (dir != 0 ? 0x4200 : 0x4A00) | (key & 0xF);
        buf += secsize;
        usr += secsize;
    }
    encdec_desc *d = &ring[n];
    clear_pair(d);
    ring = m_ring;
    d = &ring[n];
    encdec_desc *p = &ring[n + 1];
    d->src = m_buf_sb | SB_VALID;
    d->src_len = 16;
    d->dst_len = 0;
    d->dst = 0;
    d->pad14 = 0;
    d->cmd = 0x4C00;
    d->next = (m_ring_sb + 32 * (n + 1)) | SB_VALID;
    p->src_len = 512;
    d->flags = 0x8000;
    p->src = m_work_sb | SB_VALID;
    p->dst_len = 512;
    p->dst = m_work_sb | SB_VALID;
    p->pad14 = 0;
    p->next = 0;
    p->flags = 0xA000;
    u64 base = m_dma->m_ea;
    *encdec_reg(base, 0) = m_ring_sb;
    volatile u32 *ctl = encdec_reg(base, 4);
    *ctl = (*ctl | 0x10) & ~1u;
    p->cmd = (key & 0xF) | 0x4A00;
}

int encdec::kgen_error()
{
    volatile u32 *r = encdec_reg(m_kgen->m_ea, 160);
    if (*r & 0x80000) {
        *r |= 2;
        encdec_eieio();
        return -1;
    }
    return 0;
}

static inline void delay()
{
    s64 tb, end;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    end = tb + 100;
    __asm__ volatile("mr 1,1");
    do {
        do
            __asm__ volatile("mftb %0" : "=r"(tb));
        while (__builtin_expect((u32)tb == 0, 0));
    } while (end > tb);
    __asm__ volatile("mr 2,2");
}

int encdec::kgen_wait_ready()
{
    volatile u32 *r = encdec_reg(m_kgen->m_ea, 160);
    for (int i = 0; *r & 0x10000; ) {
        delay();
        if (++i == 50000)
            return -1;
    }
    return 0;
}

int encdec::kgen_wait_done()
{
    volatile u32 *r = encdec_reg(m_kgen->m_ea, 160);
    for (int i = 0;;) {
        u32 v = *r;
        if (v & 0x40000)
            return 0x40000;
        if (v & 0x20000)
            break;
        delay();
        if (++i == 50000)
            return -1;
    }
    *r |= 2;
    encdec_eieio();
    return 0x20000;
}

int encdec::kgen_start()
{
    volatile u32 *r = encdec_reg(m_kgen->m_ea, 160);
    *r |= 1;
    encdec_eieio();
    for (int i = 0; *r & 1; ) {
        delay();
        if (++i == 50000)
            return -1;
    }
    return 0;
}

void encdec::start()
{
    u64 base = m_dma->m_ea;
    if (*encdec_reg(base, 512) != 0) {
        if (g_encdec_debug > 0)
            console_puts("########## Test Mode Found ##########\n");
        return;
    }
    __asm__ volatile("sync" ::: "memory");
    volatile u32 *ctl = encdec_reg(base, 4);
    *ctl |= 0x80000001;
    encdec_eieio();
    (void)*ctl;
}

static inline u64 load_le(const u64 *p)
{
    u64 v;
    __asm__("ldbrx %0,0,%1" : "=r"(v) : "r"(p), "m"(*p));
    return v;
}
static inline void store_le(u64 *p, u64 v)
{
    __asm__("stdbrx %1,0,%2" : "=m"(*p) : "r"(v), "r"(p));
}

void encdec::xts_xor(u32 offset, u64 in, u64 out, u32 len, u32 secsize)
{
    u64 *iv = (u64 *)m_iv;
    for (u32 done = 0; done < len; ) {
        u32 sector = (offset + done) / secsize;
        u32 pos = offset + done - sector * secsize;
        u32 n = len - done;
        if (n > secsize - pos)
            n = secsize - pos;
        u64 lo = load_le(&iv[2 * sector]);
        u64 hi = load_le(&iv[2 * sector + 1]);
        for (u32 i = pos >> 4; i != 0; i--) {
            u64 c = lo >> 63;
            lo = (lo << 1) ^ 135 * (hi >> 63);
            hi = (hi << 1) ^ c;
        }
        for (u32 i = 0; i < n >> 4; i++) {
            u64 *s = (u64 *)in + 2 * i;
            u64 *d = (u64 *)out + 2 * i;
            store_le(d, load_le(s) ^ lo);
            store_le(d + 1, load_le(s + 1) ^ hi);
            u64 c = lo >> 63;
            lo = (lo << 1) ^ 135 * (hi >> 63);
            hi = (hi << 1) ^ c;
        }
        done += n;
        out += n & ~7u;
        in += n & ~7u;
    }
}

int encdec::initialize()
{
    if (g_encdec_debug > 0)
        console_puts("InitializeENCDEC Start.\n");
    int rc = setup();
    if (rc != 0) {
        if (g_encdec_debug > 0) {
            console_puts("ConnectBusDriver Fail : ");
            put_long(rc);
            console_puts("\n");
        }
        return rc;
    }
    u64 base = m_regs0->m_ea;
    *encdec_reg(base, 16) = 0;
    *encdec_reg(base, 20) = 31;
    *encdec_reg(base, 24) = 31;
    *encdec_reg(base, 28) = 31;
    *encdec_reg(base, 32) = 31;
    *encdec_reg(base, 36) = 31;
    *encdec_reg(base, 360) |= 0x400;
    *encdec_reg(base, 368) |= 0x400;
    encdec_eieio();
    return 0;
}

static inline void serial_number(u64 v, u32 width, u32 base)
{
    char buf[64];
    if (width > 63)
        width = 63;
    buf[width] = 0;
    for (u64 i = 0; width != 0; i++) {
        u64 x = v;
        for (u64 j = 0; j < i; j++)
            x /= base;
        width--;
        u64 d = x % base;
        buf[width] = d <= 9 ? d + '0' : d + 'a' - 10;
    }
    serial_write(buf, strlen(buf));
}

void encdec::print_number(u64 v, u32 width, u32 base)
{
    serial_number(v, width, base);
}

int encdec::sb_to_phys(u64 sb, u64 lpar, u64 *phys, u64 *left, u64 *offset)
{
    u64 a = 0, b = 0;
    u64 off;
    if (m_cached_sb > sb || (off = sb - m_cached_sb, m_cached_lpar != lpar))
        off = m_page_size;
    if (m_ctx->busy != 0 || off >= m_page_size) {
        u64 *region = (u64 *)m_bus->find_mapped_locked(sb);
        if (region == 0) {
            serial_write("ENCDEC TransSbAddrToPhyAddr search_dma_mapped_bus_region_by_sb_address Fail\n", 77);
            *offset = 0;
            *left = 0;
            *phys = 0;
            return -11;
        }
        u64 start = region[10];
        u64 *map = (u64 *)region[9];
        u64 base = m_bus->bus_of(lpar, start);
        u64 page = 1UL << map[8];
        m_page_size = page;
        u64 skip = page * ((sb - base) / page);
        m_cached_sb = base + skip;
        off = sb - m_cached_sb;
        int rc = m_ctx->client->translate_ea(start + skip, lpar, &m_cached_phys, &a, &b);
        if (rc != 0) {
            if (lpar != 0) {
                serial_write("ENCDEC TransSbAddrToPhyAddr get_physical_address Fail 0x:", 57);
                serial_number(rc, 16, 16);
                serial_write("\n", 1);
                *offset = 0;
                *left = 0;
                *phys = 0;
                return rc;
            }
            m_cached_phys = start + skip;
            *offset = off % m_page_size;
        } else {
            *offset = off;
        }
        m_cached_lpar = lpar;
        m_ctx->busy = 0;
    } else {
        *offset = off;
    }
    *phys = off + m_cached_phys;
    *left = m_page_size;
    return 0;
}
