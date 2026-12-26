#include "cellos_core.h"

void WeakLock::reorder(Waiter *w)
{
    WeakRecord *r = (WeakRecord *)w;
    if (m_holder != 0)
        m_holder->raise_ceiling(r->m_thread->m_run_priority);
}

u32 WeakLock::try_lock(CoreLink *link)
{
    WeakRecord *r = static_cast<WeakRecord *>(link);
    Thread *t = r->m_thread;
    if (m_holder == 0) {
        m_holder = t;
        return 0;
    }
    if (t == m_holder)
        return 4;
    r->m_status = 255;
    t->block(this, (Waiter *)r, 1);
    m_holder->raise_ceiling(t->m_run_priority);
    CoreLink *head = &m_waiters;
    int prio = r->m_thread->m_run_priority;
    CoreLink *i;
    for (i = head->m_next; i != head; i = i->m_next)
        if (static_cast<WeakRecord *>(i)->m_thread->m_run_priority > prio)
            break;
    CoreLink *prev = i->m_prev;
    r->m_next = i;
    r->m_prev = prev;
    i->m_prev = r;
    prev->m_next = r;
    return 255;
}

void WeakLock::wakeup(Waiter *w, u32 status)
{
    WeakRecord *r = (WeakRecord *)w;
    u8 locked = g_scheduler.lock();
    if (r->m_status == 255) {
        r->m_status = status;
        CoreLink *prev = r->m_prev;
        CoreLink *next = r->m_next;
        prev->m_next = next;
        next->m_prev = prev;
        r->m_thread->unblock(0);
    }
    if (!locked)
        g_scheduler.unlock();
}

void WeakLock::release(Thread *t, int keep)
{
    CoreLink *h = &m_waiters;
    u8 locked = g_scheduler.lock();
    if (!keep) {
        t->clear_weak();
        t->drop_ceiling();
    }
    if (!h->empty()) {
        WeakRecord *r = static_cast<WeakRecord *>(m_waiters.m_next);
        u8 counted = r->m_counted;
        Thread *holder = r->m_thread;
        m_holder = holder;
        if (!counted) {
            holder->set_weak(this);
            m_holder->m_ceilings++;
        }
        if (r->m_status == 255) {
            CoreLink *prev = r->m_prev;
            CoreLink *next = r->m_next;
            r->m_status = 0;
            prev->m_next = next;
            next->m_prev = prev;
            r->m_thread->unblock(0);
        }
    } else {
        m_holder = 0;
    }
    if (!locked)
        g_scheduler.unlock();
}

WeakLock::~WeakLock()
{
    CORE_FATAL_WHILE(m_holder != 0, 0x110070B,
                     "WeakLock::~WeakLock(): The target WeakLock object has been locked by any threads.",
                     this);
    CORE_FATAL_WHILE(!m_waiters.empty(), 0x110070B,
                     "WeakLock::~WeakLock(): The target WeakLock object has been locked by any threads.",
                     this);
}
