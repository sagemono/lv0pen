#include "ux_timer.h"
#include "ux_pthread.h"

void timeout_timer::cancel()
{
    u64 now = get_timebase();
    if (m_deadline > now) {
        arm();
        return;
    }
    ux_timer::cancel();
    m_process->m_thread->wake(8);
}

void timeout_timer::check()
{
    if (m_armed) {
        core_timer_cancel(&g_ux_core_timer);
        m_armed = 0;
    }
}

timeout_timer::~timeout_timer()
{
}

timeout_timer::timeout_timer(Process *p)
    : m_process(p)
{
}
