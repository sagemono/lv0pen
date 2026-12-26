#define UX_TIMER_OWN_GLOBALS
#include "ux_timer.h"
#include "cellos_core.h"

Timer g_ux_core_timer;
extern ux_timer g_ux_timers;

inline ux_timer::ux_timer()
{
    m_deadline = 0;
    m_armed = 0;
}

u64 ux_timer::deadline()
{
    return m_deadline;
}

void ux_timer::check()
{
    u64 now = get_timebase();
    u64 limit = ps_to_ticks(10000000000ul);
    if (m_deadline - now > limit) {
        core_timer_cancel((core_timer *)&g_ux_core_timer);
        m_armed = 0;
    }
}

inline ux_timer::~ux_timer()
{
    unlink();
}

void ux_timer::insert(ux_timer *t)
{
    ux_list_node *head = &g_ux_timers;
    ux_list_node *i;
    for (i = head->m_next; i != head; i = i->m_next)
        if (t->deadline() < static_cast<ux_timer *>(i)->deadline())
            break;
    i->link_before(t);
}

ux_timer *ux_timer::first()
{
    ux_timer *t = static_cast<ux_timer *>(g_ux_timers.m_next);
    if (t == &g_ux_timers)
        t = 0;
    return t;
}

void ux_timer::cancel()
{
    m_deadline = 0;
    m_armed = 0;
    unlink();
}

bool ux_timer::arm()
{
    m_armed = 1;
    u64 when = m_deadline;
    u64 now = get_timebase();
    if (now < m_deadline && m_deadline - now > 0x7FFFFFFF)
        when = now + 0x7FFFFFFF;
    u64 old = 0;
    bool busy = core_timer_set((core_timer *)&g_ux_core_timer, when, &old) == 2;
    return !busy;
}

ux_timer g_ux_timers;
