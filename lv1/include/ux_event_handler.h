#ifndef LV1_UX_EVENT_HANDLER_H
#define LV1_UX_EVENT_HANDLER_H

#include "ux_runtime.h"

class Process;
class core_interrupt;
class core_thread;

class ux_irq_thread {
public:
    ux_irq_thread(long slot);
    virtual ~ux_irq_thread();
    virtual void handle() = 0;

    int m_status;
    long m_slot;
    Process *m_process;
    core_interrupt *m_irq;
    core_thread *m_thread;
    u64 m_stack;
};

int irq_thread_status(ux_irq_thread *h);
void irq_thread_release(ux_irq_thread *h);

class ux_event_handler : public ux_irq_thread {
public:
    ux_event_handler(int sig, long slot);
    virtual ~ux_event_handler();
    virtual void handle();

    u64 m_outlet;
    int m_signal;
};

struct ss_channel {
    u64 m_handle;

    int call(const u8 *const *args, u64 *out);
};

#endif
