#define CORE_THREAD_CONFIG_BOOL
#include "cellos_core.h"

class HandlerThread;

int interrupt_priority(u32 irq);

class ThreadHandler : public HandlerBase {
public:
    ThreadHandler(short irq);
    virtual ~ThreadHandler() { }

    u32 detach();
    u32 attach(HandlerThread *t);

    short m_irq;
    HandlerThread *m_thread;
};

class HandlerThread : public Thread, public Callback {
public:
    HandlerThread();
    virtual ~HandlerThread() { }
    virtual void vfn8();
    virtual void call();

    void set_handler(ThreadHandler *h);
    u32 configure(const ThreadConfig *cfg);

    ThreadHandler *m_handler;
    ThreadConfig m_config;
};

u32 ThreadHandler::detach()
{
    if (m_thread != 0)
        m_thread->set_handler(0);
    return HandlerBase::unregister() ? 0 : 9;
}

ThreadHandler::ThreadHandler(short irq)
{
    m_thread = 0;
    m_irq = irq;
}

u32 ThreadHandler::attach(HandlerThread *t)
{
    m_thread = t;
    int prio = interrupt_priority(m_irq);
    if (prio == 0)
        return 9;
    if (m_thread->m_handler != 0)
        goto busy;
    m_thread->set_handler(this);
    m_thread->setBasePriority(-prio, 0);
    if (!enable(m_irq))
        goto busy;
    return 0;
busy:
    return 7;
}

void HandlerThread::set_handler(ThreadHandler *h)
{
    m_handler = h;
}

void HandlerThread::call()
{
    terminate_self();
}

void HandlerThread::vfn8()
{
    Thread::vfn8();
    Thread::configure(&m_config);
    m_handler->vfn8();
}

u32 HandlerThread::configure(const ThreadConfig *cfg)
{
    memcpy_stub(&m_config, cfg, 76);
    return Thread::configure((ThreadConfig *)cfg);
}

HandlerThread::HandlerThread()
    : Thread(0, 1)
{
    ThreadConfig *c = &m_config;
    ThreadContext *tc = this;
    c->m_24 = 0;
    c->m_32 = 0;
    c->m_16 = 0;
    c->m_48 = 0;
    c->m_52 = 0;
    tc->m_ctx_flags |= 1;
    c->entry = 0;
    m_wait_reason = 0x1500000;
    m_handler = 0;
    c->m_40 = 0;
    c->m_56 = 0;
    c->m_64 = 0;
    c->arg = 0;
    c->m_72 = 0;
    c->m_73 = 0;
    c->m_74 = 0;
    c->m_75 = 0;
}
