#include "cellos_core.h"

void scheduler_idle();
void scheduler_on_start(ThreadContext *ctx);
void scheduler_on_exit(ThreadContext *ctx);
ThreadContext *Scheduler_onStop(ThreadContext *ctx, int cause, u64 info);
struct terminate_request;
ThreadContext *scheduler_on_terminate(terminate_request *r);
ThreadContext *scheduler_on_preempt(ThreadContext *ctx);
void ux_nop();
void boot_zero_thread();

typedef void (*ctor_fn)();
extern ctor_fn s10_ctors_start[];
extern ctor_fn s10_ctors_end[];

const CoreConfig *g_core_config;
u64 g_dummy_thread[872 / 8];
static u64 g_initial_thread[872 / 8];
static char g_initial_stack[32768];

void run_s10_constructors()
{
    for (ctor_fn *p = s10_ctors_start; p != s10_ctors_end; p++)
        (*p)();
}

void initial_thread_entry(void *)
{
    ((Thread *)g_dummy_thread)->~Thread();
    decrementer_start();
    context_resume_init();
    mmu_start();
    run_s10_constructors();
    nucleus_start();
    boot_zero_thread();
}

void core_boot(const CoreConfig *cfg)
{
    core_hooks *h = &g_core_hooks;
    g_core_config = cfg;
    h->on_fatal = (ThreadContext *(*)(ThreadContext *, long, const void *))Scheduler_onStop;
    h->m_8 = (u64)scheduler_on_preempt;
    h->on_interrupt = (u64 (*)(HandlerBase *))scheduler_on_terminate;
    h->m_24[0] = (u64)ux_nop;
    h->m_24[1] = (u64)scheduler_on_exit;
    h->m_24[2] = (u64)scheduler_on_start;
    timer_queue_init();
    scheduler_init(cfg);

    Thread *t = new (g_initial_thread) Thread("initial thread", 0);
    ThreadConfig tc;
    tc.m_75 = 0;
    tc.entry = initial_thread_entry;
    tc.m_40 = 0;
    tc.m_48 = 0;
    tc.m_52 = 0;
    tc.m_56 = 0;
    tc.m_64 = 0;
    tc.m_72 = 1;
    tc.m_16 = 0;
    tc.m_73 = 1;
    tc.m_74 = 1;
    tc.m_32 = ((u64)g_initial_stack + sizeof g_initial_stack - 31) & ~15UL;
    tc.arg = 0;
    tc.m_24 = 0;
    t->configure(&tc);
    t->setBasePriority(cfg->m_36, 0);
    t->terminate_self();

    Thread *dummy = new (g_dummy_thread) Thread("dummy thread", 0);
    h->current = dummy;
    nucleus_unlock(0);
    g_scheduler.unlock();
}
