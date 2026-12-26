#include "ux_timer.h"
#include "ux_process.h"

void alarm_timer::cancel()
{
    u64 now = get_timebase();
    if (m_deadline > now) {
        arm();
        return;
    }
    ux_timer::cancel();
    m_process->signal(14);
}

alarm_timer::~alarm_timer()
{
}

alarm_timer::alarm_timer(Process *p)
    : m_process(p)
{
}
