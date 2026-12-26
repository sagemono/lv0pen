#include "ux_spu_thread.h"

extern int g_sig_spu_mailbox;
extern int g_sig_spu_stop;

void spu_class2_handler::reset()
{
}

void spu_class2_handler::unmask(u64 bits)
{
    m_mask |= bits;
    kernel_set_spe_interrupt_mask(m_spu, 2, m_mask);
}

void spu_class2_handler::handle()
{
    u64 stat = 0;
    kernel_get_spe_interrupt_status(m_spu, 2, &stat);
    u64 bit;
    while ((bit = stat & -stat) != 0) {
        if (bit == 1) {
            spu_context *c = static_cast<spu_context *>(
                (ux_resource *)m_process->find_child(m_spu, 2));
            u64 v = 0;
            if (kernel_spe_read_priv2(m_spu, 0x4000, &v) == 0) {
                c->m_mailbox = v;
                m_mask &= ~1UL;
                kernel_set_spe_interrupt_mask(m_spu, 2, m_mask);
                m_process->signal(g_sig_spu_mailbox);
            }
        } else if (bit == 2) {
            m_process->signal(g_sig_spu_stop);
        }
        kernel_clear_spe_interrupt_status(m_spu, 2, bit);
        stat &= ~bit;
    }
}

spu_class2_handler::~spu_class2_handler()
{
}

spu_class2_handler::spu_class2_handler(u64 spu)
    : ux_irq_thread(0)
{
    m_spu = spu;
    m_outlet = 0;
    m_mask = 0;
    if (m_status != 0)
        return;
    m_process = current_pthread()->m_process;
    if (kernel_get_spe_irq_outlet(m_spu, 2, &m_outlet) != 0) {
        m_status = -65536;
        return;
    }
    if (core_irq_connect(63 - m_slot, m_outlet) != 0) {
        m_status = 13;
        return;
    }
    m_mask = 3;
    if (kernel_set_spe_interrupt_mask(m_spu, 2, 3) != 0) {
        m_status = -65536;
        return;
    }
    m_status = 0;
}
