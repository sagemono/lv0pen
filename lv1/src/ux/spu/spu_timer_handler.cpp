#include "ux_spu_thread.h"

#include "ux_timer.h"

void spu_timer_handler::handle()
{
    spu_context *c = static_cast<spu_context *>(
        (ux_resource *)m_process->find_child(m_spu, 2));
    u64 ea = 0;
    kernel_lpar_translate(1, c->m_ls, &ea);
    u64 status = *(u64 *)(ea - 0x4000000000000000UL + 3856) & 0xF;
    switch (status) {
    case 2:
        m_process->signal(38);
        break;
    case 1:
        m_process->signal(39);
        break;
    case 4:
        m_process->signal(35);
        break;
    case 8:
        m_process->signal(34);
        break;
    }
}

spu_timer_handler::~spu_timer_handler()
{
}

spu_timer_handler::spu_timer_handler(u64 spu, u64 seconds)
    : ux_event_handler(0, 0)
{
    m_spu = spu;
    if (m_outlet == 0)
        return;
    u64 ticks = ps_to_ticks(1000000000000UL * seconds);
    if (kernel_set_spe_transition_notifier(m_spu, 1, m_outlet) != 0 || core_spu_set_timer(m_spu, ticks) != 0)
        m_status = -65536;
    else
        m_status = 0;
}
