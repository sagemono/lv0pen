#define CORE_LINK_CTOR
#include "cellos_core.h"

class ExceptionHandlingDaemon : public Thread, public Waitable {
public:
    ExceptionHandlingDaemon();
    virtual ~ExceptionHandlingDaemon() { }
    virtual void reorder(Waiter *) { }
    virtual void wakeup(Waiter *, u32) { }

    void post(Thread *t);
    void configure(const ThreadConfig &cfg);
    void run();
    static void entry(void *self);

    CoreLink m_queue;
};

Thread *Thread::self()
{
    return this;
}

void ExceptionHandlingDaemon::post(Thread *t)
{
    CoreLink *l = t;
    CoreLink *prev = m_queue.m_prev;
    l->m_next = &m_queue;
    l->m_prev = prev;
    prev->m_next = l;
    m_queue.m_prev = l;
    if (m_flags & 1)
        Thread::unblock(0);
}

void ExceptionHandlingDaemon::configure(const ThreadConfig &cfg)
{
    ThreadConfig c;
    memcpy_stub(&c, &cfg, 76);
    c.arg = this;
    c.m_16 = 0;
    c.m_72 = 1;
    c.m_73 = 1;
    c.entry = entry;
    Thread::configure(&c);
}

ExceptionHandlingDaemon::ExceptionHandlingDaemon()
    : Thread("exception handling daemon", 1)
{
}

void ExceptionHandlingDaemon::run()
{
    u8 fatal = 0;
    CoreLink *h = &m_queue;
    for (;;) {
        u32 s = nucleus_lock();
        while (h->m_next == h) {
            u8 locked = g_scheduler.lock();
            nucleus_unlock(s);
            block(static_cast<Waitable *>(this), 0, 0);
            if (fatal == 0) {
                if (!locked)
                    g_scheduler.unlock();
            } else {
                g_scheduler.unlock();
            }
            s = nucleus_lock();
        }
        Scheduler *sched = &g_scheduler;
        fatal = sched->m_locked;
        Thread *t = static_cast<Thread *>(h->m_next);
        CoreLink *prev = t->m_prev;
        CoreLink *next = t->m_next;
        prev->m_next = next;
        next->m_prev = prev;
        nucleus_unlock(s);
        t->on_event10();
        if (fatal != 0) {
            if (sched->m_locked != 0) {
                if (t->m_flags != 0)
                    core_assert("../src/Core/common/ExceptionHandlingDaemon.cc", 124,
                                "ExceptionHandlingDaemon detects a fatal error.\n");
            } else if ((u8)t->wait_reason() == 26 && t->m_flags != 0) {
                core_assert("../src/Core/common/ExceptionHandlingDaemon.cc", 130,
                            "ExceptionHandlingDaemon detects a fatal error.\n");
            }
        }
    }
}

void ExceptionHandlingDaemon::entry(void *self)
{
    static_cast<ExceptionHandlingDaemon *>(self)->run();
}
