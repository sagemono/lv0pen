#define CORE_LINK_CTOR
#define CORE_TIMER_FLAG_BOOL
#include "cellos_core.h"

void TimerEvent::set_time(u64 t)
{
    u32 s = nucleus_lock();
    if (m_armed)
        disarm();
    m_time = t;
    if (m_armed)
        arm();
    nucleus_unlock(s);
}

void TimerEvent::disarm()
{
    TimerQueue::instance()->remove(this);
}

void TimerEvent::arm()
{
    TimerQueue::instance()->add(this);
}

TimerEvent::TimerEvent()
{
    m_time = 0;
    m_armed = 0;
}

TimerEvent::~TimerEvent()
{
    TimerQueue::instance()->remove(this);
}
