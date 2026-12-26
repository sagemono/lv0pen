#include "ux_fs.h"

extern u64 g_max_sleep_us;

long ux_usleep(u64 us)
{
    u64 max = g_max_sleep_us;
    Process *p = current_pthread()->m_process;
    wake_timer t(p);
    if (max > us)
        max = us;
    t.m_deadline = get_timebase() + ps_to_ticks(1000000 * max);
    ux_timer::insert(&t);
    return p->m_thread->sleep(0, 1);
}
