#include "ux_fs.h"

unsigned int sys_alarm(unsigned int seconds)
{
    Process *p = current_pthread()->m_process;
    alarm_timer *t = &p->m_alarm;
    u64 now = get_timebase();
    unsigned int left = 0;
    if (t->m_deadline != 0) {
        t->unlink();
        u64 when = t->deadline();
        u64 ticks = 0;
        if (now < when)
            ticks = (unsigned int)(when - now);
        long ps = ticks_to_ps(ticks);
        left = ps / 1000000000 / 1000UL;
    }
    if (seconds != 0) {
        t->m_deadline = now + ps_to_ticks(1000000000000UL * seconds);
        ux_timer::insert(t);
        return left;
    }
    if (t->m_deadline != 0) {
        t->m_deadline = 0;
        t->unlink();
    }
    return left;
}
