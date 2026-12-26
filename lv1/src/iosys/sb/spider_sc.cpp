#define SYSMGR_CHANNEL_IMPL
#define IO_IRQ_ADD_HANDLER
#include "vuart_sys.h"
#include "console.h"
#include "loader_param.h"
#include "rw_spin_lock.h"

typedef unsigned int u32;

#define SC_RX           0x8C000
#define SC_TC           0x8CFF0
#define SC_RC           0x8CFF4
#define HV_TX           0x8D000
#define HV_TC           0x8DFF0
#define HV_RC           0x8DFF4
#define SC_IRQ_STATUS   0x8E000
#define SC_IRQ_CAUSE    0x8E004
#define SC_DOORBELL     0x8E100

#define SC_STATUS_HEADER    0xFE92ECA0695FE801UL
#define SC_STATUS_CHECKSUM  0xFE92ECA0695FE802UL

extern __thread irq_plug_target t_hv_thread;

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

static inline void eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}

static inline volatile u32 &sc_reg(char *regs, u64 off)
{
    return *(volatile u32 *)(regs + off);
}

__attribute__((used)) inline u16 sysmgr_checksum(sysmgr_header *h)
{
    u16 sum = 0;
    for (u64 i = 0; i < 6; i++)
        sum += ((unsigned char *)h)[i];
    return sum + 0x8000;
}

__attribute__((used)) inline bool sysmgr_checksum_ok(sysmgr_header *h)
{
    if (__builtin_expect(h->version != 1, 0))
        return false;
    if (__builtin_expect(sysmgr_checksum(h) != h->checksum, 0))
        return false;
    if (__builtin_expect(h->size != h->capacity, 0))
        return false;
    bool big = h->size + 16UL > 2048;
    return !big;
}

static inline void sc_ack(char *regs)
{
    sc_reg(regs, HV_RC) = (u16)(sc_reg(regs, HV_RC) + 1) * 0x10001;
    eieio();
    sc_reg(regs, SC_DOORBELL) = 1;
    eieio();
}

sysmgr_channel::sysmgr_channel(char *regs)
{
    m_regs = regs;
    m_state = 0;
    memset_stub(m_rx_buf, 0, sizeof m_rx_buf);
    m_rx.size = 2032;
    m_tx_lock = 0;
    m_rx.payload = m_rx_buf + 16;
    m_rx.header = &m_rx_header;
    ppe_thread *t = t_hv_thread.m_thread;
    io_irq_table *table = (&g_io_irq_table)[*(int *)((char *)t->m_unit + 4)];
    if (table->add_handler(14, this, &sysmgr_channel::on_interrupt) != 0) {
        console_puts("[spider_sc] doesn't add internal interrupt handler\n");
        abort();
    }
    if (table->route(14, t->m_thread) != 0) {
        console_puts("[spider_sc] doesn't connect internal interrupt handler\n");
        abort();
    }
    sc_reg(m_regs, SC_IRQ_STATUS) = 2;
}

u64 g_syscon_protocol_version = ~0UL;

__attribute__((used)) inline bool rsx_console_enabled()
{
    if (g_syscon_protocol_version == ~0UL) {
        loader_param_table *t = loader_params();
        if (platform_mode_zero(t) || !loader_param_get(t, "sys.syscon.protocol_version",
                                                       &g_syscon_protocol_version))
            g_syscon_protocol_version = 0;
    }
    return g_syscon_protocol_version == 1;
}

bool sysmgr_channel::busy()
{
    if (m_tx_lock != 0)
        return true;
    u32 tc = sc_reg(m_regs, HV_TC);
    u32 rc = sc_reg(m_regs, SC_RC);
    u32 diff = (u16)(rc ^ tc);
    return diff != 0;
}

u64 sysmgr_channel::receive(sysmgr_iov *m)
{
    char *regs = m_regs;
    sysmgr_header *h = m->header;
    for (u64 i = 0; i < 4; i++)
        ((u32 *)h)[i] = ((volatile u32 *)(regs + SC_RX))[i];
    if (__builtin_expect(!sysmgr_checksum_ok(h), 0)) {
        console_puts("[spider_sc] message header from syscon is not correct.\n");
        console_puts("header = ");
        put_number((u64)m->header, 16, 16);
        console_puts("\n");
        sc_ack(m_regs);
        return SC_STATUS_HEADER;
    }
    u32 *p = (u32 *)m->payload;
    u32 words = (h->size + 3UL) >> 2;
    u32 at = (SC_RX + 16) / 4;
    for (u32 i = 0; i < words; i++)
        p[i] = ((volatile u32 *)regs)[at++];
    u32 sum = ((volatile u32 *)regs)[at];
    bool ok = false;
    if (sysmgr_checksum_ok(h)) {
        u16 s = 0;
        for (u64 i = 0; i < 16; i++)
            s -= ((unsigned char *)h)[i];
        unsigned char *b = (unsigned char *)p;
        for (u32 i = 0; i < h->size; i++)
            s -= *b++;
        ok = (u16)(sum ^ s) == 0;
    }
    if (ok) {
        sc_ack(regs);
        return 0;
    }
    console_puts("[spider_sc] message from syscon is checksum error.\n");
    sc_ack(m_regs);
    return SC_STATUS_CHECKSUM;
}

void sysmgr_channel::on_interrupt(void *source, bool *unmask)
{
    char *regs = m_regs;
    sc_reg(regs, SC_IRQ_STATUS) |= ~2u;
    u32 cause = sc_reg(regs, SC_IRQ_CAUSE);
    if ((cause & 2) == 0) {
        console_puts("[spider_sc] syscon sends other port interrupt(0x");
        g_console.set_base(16);
        put_long(cause);
        console_puts(").\n");
        abort();
    }
    int tc = (u16)sc_reg(regs, SC_TC);
    int rc = (u16)sc_reg(regs, HV_RC);
    if (tc != rc) {
        if (tc != (u16)(rc + 1)) {
            console_puts("sc_tc = ");
            g_console.set_base(10);
            put_long(tc);
            console_puts(", sc_rc = ");
            g_console.set_base(10);
            put_long(rc);
            console_puts("\n");
            abort();
        }
    } else
        rc = tc;
    if ((u16)(rc + 1) == tc) {
        if (receive(&m_rx) == 0) {
            g_system_vuart->send(&m_rx_header);
            *unmask = true;
            sc_reg(m_regs, SC_IRQ_STATUS) = 2;
            return;
        }
        regs = m_regs;
    }
    *unmask = true;
    sc_reg(regs, SC_IRQ_STATUS) = 2;
}

void sysmgr_channel_init()
{
    if (!rsx_console_enabled())
        return;
    char *regs = (char *)ioif1_address(loader_params());
    g_sysmgr_channel = new (std::nothrow) sysmgr_channel(regs);
}

u64 sysmgr_channel::send(sysmgr_iov *m)
{
    sysmgr_header *h = m->header;
    if (!sysmgr_checksum_ok(h))
        return SC_STATUS_HEADER;
    for (;;) {
        if (rw_spin_lock::compare_and_swap(&m_tx_lock, 0, 1) == 0)
            break;
        while (m_tx_lock != 0)
            ;
    }
    char *regs = m_regs;
    while ((u16)sc_reg(regs, HV_TC) == (u16)(sc_reg(regs, SC_RC) + 1))
        ;
    h = m->header;
    for (u64 i = 0; i < 4; i++)
        ((volatile u32 *)(regs + HV_TX))[i] = ((u32 *)h)[i];
    u32 size = h->size;
    unsigned char *b = (unsigned char *)m->payload;
    u32 words = size >> 2;
    u32 at = HV_TX + 16;
    for (u32 i = 0; i < words; i++, at += 4)
        sc_reg(regs, at) = ((u32 *)b)[i];
    if (size & 3) {
        u32 w = 0;
        for (u32 i = 0; i < size - words * 4; i++)
            w += b[words * 4 + i] << (8 * (3 - i));
        sc_reg(regs, at) = w;
        at += 4;
    }
    u16 s = 0;
    for (u64 i = 0; i < 16; i++)
        s -= ((unsigned char *)h)[i];
    for (u32 i = 0; i < h->size; i++)
        s -= *b++;
    sc_reg(regs, at) = s;
    eieio();
    sc_reg(regs, HV_TC) = (u16)(sc_reg(regs, HV_TC) + 1) * 0x10001;
    eieio();
    sc_reg(regs, SC_DOORBELL) = 1;
    eieio();
    m_tx_lock = 0;
    __asm__ volatile("lwsync" ::: "memory");
    return 0;
}

void copy_to_io(u64 dst, u64 src, u64 n)
{
    if (n == 0)
        return;
    u64 *d = (u64 *)dst;
    u64 *s = (u64 *)src;
    if (((dst | src) & 7) == 0) {
        u64 *end = (u64 *)(dst + (n & ~7UL));
        while (d < end)
            *d++ = *s++;
    }
    if (((u64)d & 3) == 0 && ((u64)s & 3) == 0) {
        u32 *end = (u32 *)(dst + (n & ~3UL));
        while ((u32 *)d < end) {
            *(u32 *)d = *(u32 *)s;
            d = (u64 *)((u32 *)d + 1);
            s = (u64 *)((u32 *)s + 1);
        }
    }
    unsigned char left = dst + n - (u64)d;
    if (left != 0) {
        int shift = 8 * (4 - left);
        *(u32 *)d = *(u32 *)s >> shift << shift;
    }
}

void copy_from_io(u64 dst, u64 src, u64 n)
{
    if (n == 0)
        return;
    u64 *d = (u64 *)dst;
    u64 *s = (u64 *)src;
    if (((dst | src) & 7) == 0) {
        u64 *end = (u64 *)(dst + (n & ~7UL));
        while (d < end)
            *d++ = *s++;
    }
    if (((u64)d & 3) == 0 && ((u64)s & 3) == 0) {
        u32 *end = (u32 *)(dst + (n & ~3UL));
        while ((u32 *)d < end) {
            *(u32 *)d = *(u32 *)s;
            d = (u64 *)((u32 *)d + 1);
            s = (u64 *)((u32 *)s + 1);
        }
    }
    unsigned char left = dst + n - (u64)d;
    if (left != 0) {
        u32 w = *(u32 *)s;
        unsigned char *b = (unsigned char *)d;
        for (unsigned char i = 0; i < left; i++)
            b[i] = ((unsigned char *)&w)[i];
    }
}
