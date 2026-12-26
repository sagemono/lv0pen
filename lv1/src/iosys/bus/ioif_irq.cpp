#define IO_IRQ_ADD_HANDLER
#include "iosys_ioif.h"
#include "io_irq.h"
#include "console.h"

void sb_irq_begin(int irq);
void sb_irq_end(int irq);

class sb_irq_mask {
public:
    void enable(int irq);
};
extern sb_irq_mask *g_sb_irq_mask;

void ioif_irq::on_interrupt(void *source, bool *unmask)
{
    long rc = m_fn(m_arg);
    *unmask = true;
    if (rc == 1)
        *unmask = false;
}

ioif_irq::~ioif_irq()
{
}

void ioif_irq::on_interrupt_acked(void *source, bool *unmask)
{
    sb_irq_begin(m_irq);
    long rc = m_fn(m_arg);
    *unmask = true;
    if (rc == 1)
        *unmask = false;
    sb_irq_end(m_irq);
}

ioif_irq::ioif_irq(long (*fn)(void *), void *arg, int irq)
    : m_fn(fn), m_arg(arg), m_irq(irq), m_table(g_io_irq_table)
{
    if (get_ioif() == 0 || get_ioif()->m_468 <= 2) {
        m_table->add_handler(irq, this, &ioif_irq::on_interrupt);
        return;
    }
    m_table->add_handler(irq, this, &ioif_irq::on_interrupt_acked);
    if (g_sb_irq_mask != 0)
        g_sb_irq_mask->enable(irq);
}

static inline u32 tir(u64 off)
{
    return *(volatile u32 *)(0x24000000000UL + off);
}

void dump_interrupts(long irq)
{
    console_puts("### Dump INTERRUPTS ###\n");
    console_puts("TIRCS 0x");
    g_console.set_base(16);
    put_long(0x8144);
    console_puts(" : 0x");
    put_long(tir(0x8144));
    console_puts("\n");
    console_puts("TIRDEN 0x");
    g_console.set_base(16);
    put_long(0x8004);
    console_puts(" : 0x");
    put_long(tir(0x8004));
    console_puts("\n");
    console_puts("TIREMSKA 0x");
    g_console.set_base(16);
    put_long(0x8040);
    console_puts(" : 0x");
    put_long(tir(0x8040));
    console_puts("\n");
    console_puts("TIREMSKB 0x");
    g_console.set_base(16);
    put_long(0x8044);
    console_puts(" : 0x");
    put_long(tir(0x8044));
    console_puts("\n");
    console_puts("TIRPIEN 0x");
    g_console.set_base(16);
    put_long(0x8444);
    console_puts(" : 0x");
    put_long(tir(0x8444));
    console_puts("\n");
    console_puts("TIRPNDA 0x");
    g_console.set_base(16);
    put_long(0x8100);
    console_puts(" : 0x");
    put_long(tir(0x8100));
    console_puts("\n");
    console_puts("TIRPNDB 0x");
    g_console.set_base(16);
    put_long(0x8104);
    console_puts(" : 0x");
    put_long(tir(0x8104));
    console_puts("\n");
    console_puts("TIRPPNDA 0x");
    g_console.set_base(16);
    put_long(0x8400);
    console_puts(" : 0x");
    put_long(tir(0x8400));
    console_puts("\n");
    console_puts("TIRPPNDB 0x");
    g_console.set_base(16);
    put_long(0x8404);
    console_puts(" : 0x");
    put_long(tir(0x8404));
    console_puts("\n");
    u64 cfga = 0x8200 + irq * 8;
    console_puts("TIRCFGA[");
    g_console.set_base(10);
    put_long(irq);
    console_puts("] 0x");
    g_console.set_base(16);
    put_long(cfga);
    console_puts(" : 0x");
    put_long(tir(cfga));
    console_puts("\n");
    u64 cfgb = 0x8204 + irq * 8;
    console_puts("TIRCFGB[");
    g_console.set_base(10);
    put_long(irq);
    console_puts("] 0x");
    g_console.set_base(16);
    put_long(cfgb);
    console_puts(" : 0x");
    put_long(tir(cfgb));
    console_puts("\n");
}
