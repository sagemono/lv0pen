#define CORE_TIMER_FLAG_BOOL
#include "cellos_core.h"
#include "ux_runtime.h"

void core_platform_2b2f04();
void core_platform_2b2f10(u64 t);

extern TimerQueue g_timer_queue;

static inline u64 event_time(TimerEvent *e)
{
    u32 s = nucleus_lock();
    u64 t = e->m_time;
    nucleus_unlock(s);
    return t;
}

void TimeoutCallback::call()
{
    m_waiter->wake(5);
}

void TimeoutCallback::fire()
{
    m_queue->wakeup(m_waiter, 5);
}

TimeoutCallback::TimeoutCallback(Waitable *q, Waiter *w, u64 time)
{
    set_time(time);
    m_queue = q;
    m_waiter = w;
}

Timer::Timer()
    : WaitQueue(0)
{
    m_period = 0;
    m_periodic = false;
}

void Timer::wakeup(Waiter *w, u32 status)
{
    u8 locked = g_scheduler.lock();
    w->wake(status);
    if (!locked)
        g_scheduler.unlock();
}

u64 Timer::cancel()
{
    TimerEvent *ev = this;
    u8 locked = g_scheduler.lock();
    if (!ev->m_armed) {
        if (!locked)
            g_scheduler.unlock();
        return 0;
    }
    u64 t = event_time(ev);
    ev->disarm();
    while (m_waiters.m_next != &m_waiters)
        first()->wake(2);
    if (!locked)
        g_scheduler.unlock();
    return t;
}

void Timer::fire()
{
    u8 locked = g_scheduler.lock();
    while (m_waiters.m_next != &m_waiters)
        first()->wake(0);
    if (m_periodic) {
        TimerEvent *ev = this;
        ev->set_time(event_time(ev) + m_period);
        ev->arm();
    }
    if (!locked)
        g_scheduler.unlock();
}

u32 Timer::wait(u64 time)
{
    TimerEvent *ev = this;
    u8 locked = g_scheduler.lock();
    m_periodic = false;
    ev->set_time(time);
    ev->arm();
    Thread *t = current_thread();
    TimerWaiter w(t, this, 0);
    u32 rc = t->state();
    if (rc != 0) {
        if (!locked)
            g_scheduler.unlock();
        return rc;
    }
    t->block(this, &w, 0);
    enqueue(&w);
    if (!locked)
        g_scheduler.unlock();
    return w.m_status;
}

Timer::~Timer()
{
    CORE_FATAL_WHILE(!m_waiters.empty(), 0xE0071F,
                     "Timer::~Timer(): deleting a timer while some threads are waiting on the timer.",
                     this);
    TimerEvent::disarm();
}

TimerQueue *TimerQueue::instance()
{
    return &g_timer_queue;
}

void TimerQueue::add(TimerEvent *e)
{
    u64 t = event_time(e);
    u8 locked = g_scheduler.lock();
    if (!e->m_armed) {
        CoreLink *h = &m_events;
        CoreLink *i;
        for (i = h->m_next; i != h; i = i->m_next)
            if (t <= event_time(static_cast<TimerEvent *>(i)))
                break;
        CoreLink *l = e;
        CoreLink *prev = i->m_prev;
        l->m_next = i;
        e->m_armed = 1;
        l->m_prev = prev;
        prev->m_next = l;
        i->m_prev = l;
        if (!m_busy && m_events.m_next == &static_cast<CoreLink &>(*e))
            core_platform_2b2f10(t);
    }
    if (!locked)
        g_scheduler.unlock();
}

void TimerQueue::expire()
{
    u8 locked = g_scheduler.lock();
    m_busy = 1;
    if (!locked)
        g_scheduler.unlock();
    while (!m_events.empty()) {
        TimerEvent *e = static_cast<TimerEvent *>(m_events.m_next);
        u64 now = get_timebase();
        u64 t = event_time(e);
        if (now < t) {
            core_platform_2b2f10(t);
            break;
        }
        e->m_armed = 0;
        CoreLink *prev = e->m_prev;
        CoreLink *next = e->m_next;
        prev->m_next = next;
        next->m_prev = prev;
        e->fire();
    }
    m_busy = 0;
}

void TimerQueue::remove(TimerEvent *e)
{
    u8 locked = g_scheduler.lock();
    if (e->m_armed) {
        TimerEvent *first = static_cast<TimerEvent *>(m_events.m_next);
        e->m_armed = 0;
        CoreLink *prev = e->m_prev;
        CoreLink *next = e->m_next;
        prev->m_next = next;
        next->m_prev = prev;
        if (!m_busy && first == e) {
            if (m_events.m_next == &m_events)
                core_platform_2b2f04();
            else
                core_platform_2b2f10(event_time(static_cast<TimerEvent *>(m_events.m_next)));
        }
    }
    if (!locked)
        g_scheduler.unlock();
}

void timer_queue_init()
{
    TimerQueue *q = &g_timer_queue;
    q->m_busy = 0;
    q->m_events.m_next = &q->m_events;
    q->m_events.m_prev = &q->m_events;
}
