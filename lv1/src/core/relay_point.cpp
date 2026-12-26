#include "cellos_core.h"

void RelayPoint::start()
{
    m_started = 1;
}

void RelayPoint::terminate()
{
    CoreLink *h = &m_waiters;
    m_terminated = 1;
    while (h->m_next != h)
        static_cast<Waiter *>(h->m_next)->wake(0);
}

bool RelayPoint::pending()
{
    u32 s = nucleus_lock();
    int rc = 0;
    if (m_started)
        rc = !m_terminated;
    nucleus_unlock(s);
    return rc;
}

void RelayPoint::wakeup(Waiter *w, u32 status)
{
    u32 s = nucleus_lock();
    w->wake(status);
    nucleus_unlock(s);
}

RelayPoint::RelayPoint()
    : WaitQueue(0)
{
    m_started = 0;
    m_terminated = 0;
}

u32 RelayPoint::wait(Thread *t, Waiter *w)
{
    u8 locked = g_scheduler.lock();
    if (m_terminated) {
        if (!locked)
            g_scheduler.unlock();
        return 0;
    }
    if (!locked) {
        enqueue(w);
        t->block(this, w, 0);
        g_scheduler.unlock();
        u32 rc = w->m_status;
        if (rc != 255)
            return rc;
    }
    CORE_MISUSE(0xC0211A, "RelayPoint::wait: This member function is called when the scheduler is locked.");
    return 17;
}

u32 RelayPoint::wait()
{
    Thread *t = current_thread();
    TimedWaiter w(t, this, 0);
    return wait(t, &w);
}

static inline bool has_waiters(RelayPoint *rp)
{
    CoreLink *h = &rp->m_waiters;
    u32 s = nucleus_lock();
    CoreLink *next = h->m_next;
    nucleus_unlock(s);
    return h != next;
}

static inline bool still_running(RelayPoint *rp)
{
    u32 s = nucleus_lock();
    bool r = rp->m_started && !rp->m_terminated;
    nucleus_unlock(s);
    return r;
}

RelayPoint::~RelayPoint()
{
    CORE_FATAL_WHILE(has_waiters(this), 0xC0071F,
                     "RelayPoint::~RelayPoint(): The RelayPoint object is deleted while some threads are waiting on it",
                     this);
    CORE_FATAL_WHILE(still_running(this), 0xC0071C,
                     "RelayPoint::~RelayPoint(): The RelayPoint object is deleted while the thread associated to it has not been terminated.",
                     this);
}
