#include "ux_fs.h"
#include "ux_region_manager.h"

int ux_sleep(u64 seconds)
{
    int rc = 0;
    if (seconds == 0)
        return rc;
    if (seconds > 9999999)
        return -11;
    Process *p = current_pthread()->m_process;
    alarm_timer *a = &p->m_alarm;
    if (a != 0) {
        ux_list_node *prev = a->m_prev;
        ux_list_node *next = a->m_next;
        prev->m_next = next;
        next->m_prev = prev;
        a->m_deadline = 0;
        a->m_next = a;
        a->m_prev = a;
    }
    wake_timer t(p);
    t.m_deadline = get_timebase() + ps_to_ticks(1000000 * seconds);
    ux_timer::insert(&t);
    if (p->m_thread->sleep(0, 1) == 2) {
        rc = -13;
        t.check();
    }
    return rc;
}
