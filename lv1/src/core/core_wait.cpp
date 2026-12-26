#define CORE_WAIT_UNIT
#define CORE_LINK_CTOR
#include "cellos_core.h"

Waitable *TimedWaiter::queue()
{
    return m_queue;
}

void TimedWaiter::cancel(u32)
{
    m_thread->unblock(this);
    m_timeout.disarm();
    static_cast<WaitQueue *>(m_queue)->remove(this);
}

void WaiterTimeout::fire()
{
    u32 s = nucleus_lock();
    m_waiter->wake(5);
    nucleus_unlock(s);
}

TimedWaiter::TimedWaiter(Thread *t, Waitable *q, u64 arg)
    : Waiter(t, arg)
{
    WaiterTimeout *to = &m_timeout;
    to->m_waiter = this;
    m_queue = q;
}

TimedWaiter::~TimedWaiter()
{
}

Waitable *CvWaiter::queue()
{
    return m_cv;
}

void CvWaiter::cancel(u32 status)
{
    m_thread->unblock(this);
    if (status == 0)
        m_cv->signalled((u64)this);
    m_cv->remove(this);
}

CvWaiter::CvWaiter(Thread *t, ConditionVariable *cv, u64 arg)
    : Waiter(t, arg)
{
    m_cv = cv;
}

Waitable *MutexWaiter::queue()
{
    return (Waitable *)m_mutex;
}

void MutexWaiter::cancel(u32 status)
{
    m_thread->unblock(this);
    if (status == 0) {
        Mutex *m = m_mutex;
        m->m_owner = m_thread->self();
        m_mutex->m_order = m_mutex->m_owner->add_lock();
    }
    m_mutex->remove(this);
}

inline InheritRecord::InheritRecord(Thread *t, u64 key)
{
    CoreLink *l = this;
    m_key = key;
    m_owner = 0;
    m_thread = t;
    l->m_prev = l;
    l->m_next = l;
}

MutexWaiter::MutexWaiter(Thread *t, Mutex *m, u64 arg)
    : Waiter(t, arg), m_mutex(m), m_inherit(m_thread->self(), (u64)m_mutex)
{
}

MutexWaiter::~MutexWaiter()
{
}

Waitable *TimerWaiter::queue()
{
    return (Waitable *)m_timer;
}

void TimerWaiter::cancel(u32)
{
    m_thread->unblock(this);
    m_timer->remove(this);
    Timer *tm = m_timer;
    u32 s = nucleus_lock();
    u64 t = tm->m_time;
    nucleus_unlock(s);
    m_time = t;
}

TimerWaiter::TimerWaiter(Thread *t, Timer *tm, u64 arg)
    : Waiter(t, arg)
{
    m_timer = tm;
    m_time = 0;
}

WaitQueue::WaitQueue(u32 kind)
{
    CoreLink *h = &m_waiters;
    m_kind = kind;
    m_count = 0;
    h->m_prev = h;
    h->m_next = h;
}

Waiter *WaitQueue::first()
{
    return static_cast<Waiter *>(m_waiters.m_next);
}

void WaitQueue::remove(Waiter *w)
{
    m_count--;
    CoreLink *prev = w->m_prev;
    CoreLink *next = w->m_next;
    next->m_prev = prev;
    prev->m_next = next;
}

static inline void insert_by_priority(CoreLink *head, Waiter *w)
{
    int prio = w->m_thread->self()->m_run_priority;
    CoreLink *i;
    for (i = head->m_next; i != head; i = i->m_next) {
        Waiter *o = static_cast<Waiter *>(i);
        if (o->m_thread->self()->m_run_priority > prio)
            break;
    }
    CoreLink *l = w;
    CoreLink *prev = i->m_prev;
    l->m_next = i;
    l->m_prev = prev;
    i->m_prev = l;
    prev->m_next = l;
}

static inline void insert_waiter(WaitQueue *q, int kind, Waiter *w)
{
    switch (kind) {
    case 0: {
        CoreLink *l = w;
        l->m_next = &q->m_waiters;
        CoreLink *last = q->m_waiters.m_prev;
        l->m_prev = last;
        last->m_next = l;
        q->m_waiters.m_prev = l;
        break;
    }
    case 1:
    case 2:
        insert_by_priority(&q->m_waiters, w);
        break;
    }
}

void WaitQueue::enqueue(Waiter *w)
{
    int kind = m_kind;
    m_count++;
    insert_waiter(this, kind, w);
}

void WaitQueue::reorder(Waiter *w)
{
    int kind = m_kind;
    switch (kind) {
    case 1:
    case 2:
        w->unlink();
        insert_waiter(this, kind, w);
        break;
    }
}

void Waiter::wake(u32 status)
{
    if (m_status == 255 || m_status == 253) {
        m_status = status;
        cancel(status);
    }
}

Waiter::~Waiter()
{
}

Waiter::Waiter(Thread *t, u64 arg)
{
    m_thread = t;
    m_arg = arg;
    m_status = 255;
}
