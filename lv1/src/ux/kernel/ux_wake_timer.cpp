#include "ux_timer.h"
#include "ux_pthread.h"

void wake_timer::cancel()
{
    ux_timer::cancel();
    PThread *t = m_process->m_thread;
    if (t->m_flags & 1)
        t->wake(0);
}

void wake_timer::check()
{
    if (m_armed) {
        core_timer_cancel(&g_ux_core_timer);
        m_armed = 0;
    }
}

wake_timer::~wake_timer()
{
}

wake_timer::wake_timer(Process *p)
    : m_process(p)
{
}
