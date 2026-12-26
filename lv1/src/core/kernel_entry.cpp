#include "cellos_core.h"

class CoreHandle {
public:
    virtual ~CoreHandle();
};

typedef void (*core_hook)(int c);

static core_hook g_idle_hook;
static core_hook g_second_hook;

void call_on_stack(ThreadContext *ctx, void (*fn)(u64), u64 arg, u32 flag);

CoreConfig::CoreConfig()
{
    m_stack_size = 4096;
    m_32 = 4096;
    m_36 = 0;
    m_28 = 1024;
    m_40 = 0;
    m_priorities = 256;
}

void call_idle_hook(int c)
{
    g_idle_hook(c);
}

core_hook set_idle_hook(core_hook h)
{
    core_hook old = g_idle_hook;
    g_idle_hook = h;
    return old;
}

core_hook set_second_hook(core_hook h)
{
    core_hook old = g_second_hook;
    g_second_hook = h;
    return old;
}

CoreHandle::~CoreHandle()
{
}

void core_entry_event12(ThreadContext *ctx)
{
    Thread *t = static_cast<Thread *>(ctx);
    t->on_event12();
    if ((u32)t->state() - 1 <= 1)
        t->_terminate();
}

void core_entry_event12_only(ThreadContext *ctx)
{
    Thread *t = static_cast<Thread *>(ctx);
    t->on_event12();
}

void core_entry_call(ThreadContext *ctx, void (*fn)(u64), u64 arg, u32 flag)
{
    Thread *t = static_cast<Thread *>(ctx);
    t->on_event7();
    if (flag == 0)
        fn(arg);
    else
        call_on_stack(ctx, fn, arg, flag);
    t->state();
    t->_terminate();
}

void core_entry_exception(ThreadContext *ctx, int code, u64 info)
{
    Thread *t = static_cast<Thread *>(ctx);
    t->set_exception(code, info);
    t->on_event11();
    if ((u32)t->state() - 1 <= 1)
        t->_terminate();
}
