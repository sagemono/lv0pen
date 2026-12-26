#include "cellos_core.h"

void ConditionVariable::signalled(u64 arg)
{
    m_signals++;
    if (m_first == 0)
        m_first = arg;
}

ConditionVariable::ConditionVariable(Mutex *m)
    : WaitQueue(m->m_kind)
{
    m_signals = 0;
    m_mutex = m;
    m_first = 0;
}

void ConditionVariable::wakeup(Waiter *w, u32 status)
{
    u8 locked = g_scheduler.lock();
    w->wake(status);
    if (!locked)
        g_scheduler.unlock();
}

u32 ConditionVariable::broadcast()
{
    CoreLink *h = &m_waiters;
    u8 locked = g_scheduler.lock();
    m_first = 0;
    m_signals = 0;
    while (h->m_next != h)
        first()->wake(0);
    u32 n = m_signals;
    if (!locked)
        g_scheduler.unlock();
    return n;
}

ConditionVariable::~ConditionVariable()
{
    CORE_FATAL_WHILE(!m_waiters.empty(), 0x130071F,
                     "ConditionVariable::~ConditionVariable: There are any threads waiting for a signal arriving to the target ConditionalVariable object.",
                     this);
}

u32 ConditionVariable::wait(Thread *t, Waiter *w)
{
    if (m_mutex->m_owner != t->self()) {
        CORE_MISUSE(0x1302114, "ConditionVariable::wait: The associated Mutex object has not been locked.");
        return 17;
    }
    if (g_scheduler.lock()) {
        CORE_MISUSE(0x130211A, "ConditionVariable::wait: This member function is called when the Scheduler is locked.");
        return 17;
    }
    m_mutex->unlock(t);
    u32 rc;
    if (w != 0) {
        t->block(this, w, 0);
        enqueue(w);
        g_scheduler.unlock();
        rc = w->m_status;
    } else {
        CvWaiter cw(t, this, 0);
        t->block(this, &cw, 0);
        enqueue(&cw);
        g_scheduler.unlock();
        rc = cw.m_status;
    }
    if (rc == 0)
        return m_mutex->lock();
    return rc;
}

u32 ConditionVariable::wait()
{
    return wait(current_thread(), 0);
}
