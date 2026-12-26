#define MUTEX_FLAG_BOOL
#include "cellos_core.h"

extern PageTable *g_current_page_table;

void vdid_table_init()
{
    VdidTable *t = &g_page_table_state;
    t->m_hint = 0;
    t->current = (PageTable **)-1;
    ux_memset(t->m_used, 0, sizeof t->m_used);
    ux_memset(t->m_tables, 0xFF, sizeof t->m_tables);
    t->current = &g_current_page_table;
    g_current_page_table = (PageTable *)-1;
}

Mutex::Mutex(u32 kind)
    : WaitQueue(kind)
{
    m_owner = 0;
    m_status_call = 0;
    m_order = 0;
}

void Mutex::enqueue(Waiter *w)
{
    WaitQueue::enqueue(w);
    if (m_kind != 2)
        return;
    MutexWaiter *mw = static_cast<MutexWaiter *>(w);
    if (w == first())
        m_owner->inherit(&mw->m_inherit);
    else
        mw->m_inherit.m_owner = m_owner;
}

void Mutex::reorder(Waiter *w)
{
    WaitQueue::reorder(w);
    if (m_kind != 2)
        return;
    m_owner->update_inheritance(&static_cast<MutexWaiter *>(first())->m_inherit);
}

void Mutex::remove(Waiter *w)
{
    WaitQueue::remove(w);
    if (m_kind != 2)
        return;
    MutexWaiter *mw = static_cast<MutexWaiter *>(w);
    InheritRecord *rec = &mw->m_inherit;
    CoreLink *h = &m_waiters;
    if (m_owner == w->m_thread->self()) {
        rec->m_owner->remove_inheritance(rec);
        return;
    }
    if (!h->empty()) {
        m_owner->update_inheritance(&static_cast<MutexWaiter *>(first())->m_inherit);
        return;
    }
    rec->m_owner->remove_inheritance(rec);
}

void Mutex::wakeup(Waiter *w, u32 status)
{
    u8 locked = g_scheduler.lock();
    w->wake(status);
    if (!locked)
        g_scheduler.unlock();
}

Mutex::~Mutex()
{
    CORE_FATAL_WHILE(m_owner != 0, 0x120070B,
                     "Mutex::~Mutex(): The target Mutex object has been locked by any threads.", this);
    CORE_FATAL_WHILE(!m_waiters.empty(), 0x120070B,
                     "Mutex::~Mutex(): The target Mutex object has been locked by any threads.", this);
}

u32 Mutex::unlock(Thread *t)
{
    if (t->self() != m_owner) {
        if (m_status_call)
            CORE_MISUSE(0x1202014, "Mutex::unlock(ErrorCode): The caller thread of this function is not the owner of the target Mutex object.");
        else
            CORE_MISUSE(0x1201F14, "Mutex::unlock: The caller thread of this function is not the owner of the target Mutex object.");
        return 17;
    }
    if (m_order != m_owner->lock_count()) {
        if (m_status_call)
            CORE_MISUSE(0x1202008, "Mutex::unlock(ErrorCode): The order of releasing Mutex object is not the order of locking the Mutex object.");
        else
            CORE_MISUSE(0x1201F08, "Mutex::unlock: The order of releasing Mutex object is not the order of locking the Mutex object.");
        return 17;
    }
    m_owner->release_lock();
    u8 locked = g_scheduler.lock();
    CoreLink *h = &m_waiters;
    if (h->empty()) {
        m_owner = 0;
        if (!locked)
            g_scheduler.unlock();
        return 0;
    }
    first()->wake(0);
    if (!locked)
        g_scheduler.unlock();
    return 0;
}

u32 Mutex::unlock()
{
    return unlock(current_thread());
}

u32 Mutex::unlock(u32 error)
{
    m_status_call = 1;
    if (error == 0) {
        u32 rc = unlock(current_thread());
        m_status_call = 0;
        return rc;
    }
    m_status_call = 0;
    return 254;
}

u32 Mutex::lock(Thread *t, Waiter *w)
{
    thread_request st = t->self()->state();
    u32 rc = st;
    if (st != 0)
        return rc;
    u8 was = g_scheduler.lock();
    Thread *self = t->self();
    u8 was2 = g_scheduler.lock();
    if (m_owner != 0) {
        rc = self == m_owner ? 4 : 3;
    } else {
        m_owner = self;
        m_order = self->add_lock();
    }
    if (!was2)
        g_scheduler.unlock();
    if (rc != 3) {
        if (!was)
            g_scheduler.unlock();
        return rc;
    }
    if (was) {
        CORE_MISUSE(0x1200F1A, "Mutex::lock(): This mermber function is called when the Scheduler is locked.");
        return 17;
    }
    if (w != 0) {
        t->block(this, w, 0);
        enqueue(w);
        g_scheduler.unlock();
        return w->m_status;
    }
    MutexWaiter mw(t, this, 0);
    t->block(this, &mw, 0);
    enqueue(&mw);
    g_scheduler.unlock();
    return mw.m_status;
}

u32 Mutex::lock()
{
    u32 rc = lock(current_thread(), 0);
    if (rc == 255) {
        CORE_MISUSE(0x1200F1A, "Mutex::lock(): This mermber function is called when the Scheduler is locked.");
        rc = 17;
    }
    return rc;
}
