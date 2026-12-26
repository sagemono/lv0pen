#include "cellos_core.h"
#include "console.h"
#include "ux_runtime.h"

class Deferred {
public:
    virtual ~Deferred();
    virtual void run() = 0;

    Deferred *m_next;
};

struct terminate_request {
    char m_pad0[40];
    Thread *m_thread;
};

u32 lowest_bit32(u32 v);
void core_platform_2b2de0();
u32 set_priority_ceiling(u32 prio, core_status *st);
void context_switch(ThreadContext *tc);
class PagePool {
public:
    static u64 realAddress(u64 size, u64 align);
};

void exception_daemon_post(void *daemon, Thread *t) __asm__("_ZN23ExceptionHandlingDaemon4postEP6Thread");

inline Thread *Scheduler::top()
{
    u64 w = lowest_bit32(m_summary);
    u64 i = (w << 5) + lowest_bit32(m_bitmap[w]);
    return static_cast<Thread *>(m_queues[(u32)i].m_next);
}

Thread *last_thread()
{
    return static_cast<Thread *>((ThreadContext *)g_core_hooks.m_88);
}

inline __attribute__((used)) void Scheduler::enqueue(Thread *t, int tail)
{
    u32 i = t->m_run_priority + m_base;
    CoreLink *head = &m_queues[i];
    CoreLink *first = head->m_next;
    if (head->empty()) {
        u32 *bm = m_bitmap;
        u32 w = i >> 5;
        u32 bit = 1 << (i & 31);
        u32 b = bm[w];
        if (b == 0)
            m_summary |= 1 << w;
        bm[w] = b | bit;
    }
    if (tail) {
        CoreLink *l = t;
        CoreLink *prev = head->m_prev;
        l->m_next = head;
        l->m_prev = prev;
        head->m_prev = l;
        prev->m_next = l;
    } else {
        CoreLink *l = t;
        l->m_next = first;
        l->m_prev = head;
        head->m_next = l;
        first->m_prev = l;
    }
}

inline __attribute__((used)) void Scheduler::dequeue(Thread *t)
{
    CoreLink *next = t->m_next;
    CoreLink *prev = t->m_prev;
    prev->m_next = next;
    next->m_prev = prev;
    u32 i = t->m_run_priority + m_base;
    CoreLink *head = &m_queues[i];
    if (head->m_next != head)
        return;
    u32 w = i >> 5;
    m_bitmap[w] &= ~(1 << (i & 31));
    if (m_bitmap[w] != 0)
        return;
    m_summary &= ~(1 << w);
}

u8 Scheduler::lock()
{
    u8 old = g_scheduler.m_locked;
    g_scheduler.m_locked = 1;
    return old;
}

void scheduler_idle()
{
    for (;;)
        core_platform_2b2de0();
}

void scheduler_on_start(ThreadContext *ctx)
{
    Thread *t = static_cast<Thread *>(ctx);
    void (*fn)(Thread *) = ctx->m_on_start;
    fn(t);
}

void scheduler_on_exit(ThreadContext *ctx)
{
    Thread *t = static_cast<Thread *>(ctx);
    void (*fn)(Thread *) = ctx->m_on_exit;
    fn(t);
}

int scheduler_queue_empty(u32 prio)
{
    return !g_scheduler.m_queues[prio + g_scheduler.m_base].empty();
}

ThreadContext *Scheduler_onStop(ThreadContext *ctx, int cause, u64 info)
{
    Thread *t = static_cast<Thread *>(ctx);
    console_puts("thread = ");
    g_console.set_base(16);
    put_number((u64)t, 16, 16);
    console_puts("\n");
    console_puts("cause = ");
    g_console.set_base(10);
    put_long(cause);
    console_puts("\n");
    console_puts("info = ");
    g_console.set_base(16);
    put_long(info);
    console_puts("\n");
    u64 *regs = (u64 *)t->context();
    console_puts("srr0 = ");
    g_console.set_base(16);
    put_long(regs[1]);
    console_puts("\n");
    console_puts("srr1 = ");
    g_console.set_base(16);
    put_long(regs[2]);
    console_puts("\n");
    console_puts("lr = ");
    g_console.set_base(16);
    put_long(regs[35]);
    console_puts("\n");
    console_puts("ctr = ");
    g_console.set_base(16);
    put_long(regs[36]);
    console_puts("\n");
    for (int i = 0; i < 32; i++) {
        if ((i & 3) == 0)
            console_puts("\nGPR ");
        else
            console_puts(" ");
        put_number(regs[3 + i], 16, 16);
    }
    console_puts("\nStack trace\n");
    dump_stack_trace((stack_frame *)regs[4]);
    ux_printf("Scheduler::onStop(%p, %d, %p)\n", t, cause, info);
    t->on_exception(cause, info);
    exception_daemon_post((char *)&g_scheduler + 48, t);
    return g_scheduler.top();
}

void Scheduler::unlock()
{
    u32 s = nucleus_lock();
    m_locked = 0;
    for (Deferred *d = m_head; d != 0; d = m_head) {
        m_head = 0;
        m_tail = 0;
        do {
            d->run();
            d = d->m_next;
        } while (d != 0);
    }
    if (s != 0) {
        nucleus_unlock(s);
        return;
    }
    Thread *t = g_scheduler.top();
    if (current_thread() != t) {
        context_switch(t);
        return;
    }
    if (t->m_run_priority < 0)
        set_priority_ceiling(-t->m_run_priority, 0);
    nucleus_unlock(0);
}

int Scheduler::defer(Deferred *d)
{
    d->m_next = 0;
    u32 s = nucleus_lock();
    if (m_locked) {
        if (m_tail == 0)
            m_head = d;
        else
            m_tail->m_next = d;
        m_tail = d;
        nucleus_unlock(s);
        return 1;
    }
    m_locked = 1;
    nucleus_unlock(s);
    d->run();
    unlock();
    return 0;
}

void scheduler_requeue(Thread *t)
{
    Scheduler *s = &g_scheduler;
    bool locked = s->m_locked;
    s->m_locked = 1;
    if (t->m_flags == 0) {
        s->dequeue(t);
        s->enqueue(t, 1);
    }
    if (!locked)
        s->unlock();
}

ThreadContext *scheduler_on_terminate(terminate_request *r)
{
    Scheduler *s = &g_scheduler;
    u8 locked = s->m_locked;
    if (r != 0) {
        if (locked) {
            Thread *t = r->m_thread;
            s->defer(t ? (Deferred *)((char *)t + 872) : 0);
        } else {
            r->m_thread->terminate_self();
        }
    }
    if (locked)
        return current_context();
    return s->top();
}

ThreadContext *scheduler_on_preempt(ThreadContext *ctx)
{
    Thread *t = static_cast<Thread *>(ctx);
    t->vfn8();
    return g_scheduler.top();
}

class ExceptionHandlingDaemon : public Thread {
public:
    ExceptionHandlingDaemon();
    u32 configure(const ThreadConfig &cfg);

    char m_waitable[896 - 872];
};

class SchedulerImage : public Scheduler {
public:
    SchedulerImage(const CoreConfig *cfg);

    ExceptionHandlingDaemon m_daemon;
    Thread m_idle;
};

static inline u64 thread_stack(u32 size)
{
    u64 top = (u64)size - 31;
    char *base = (char *)PagePool::realAddress(size, 16);
    return (u64)(base + top) & ~15UL;
}

SchedulerImage::SchedulerImage(const CoreConfig *cfg)
    : m_idle("idling thread", 1)
{
    m_levels = cfg->m_priorities;
    m_base = cfg->m_4;
    m_locked = 1;
    m_head = 0;
    m_tail = 0;
    m_queues = (CoreLink *)PagePool::realAddress((u64)m_levels * 16, 8);
    u64 size = (((u64)m_levels + 31) >> 5) * 4;
    m_bitmap = (u32 *)PagePool::realAddress(size, 8);
    for (u32 i = 0; i < m_levels; i++) {
        CoreLink *q = &m_queues[i];
        q->m_prev = q;
        q->m_next = q;
    }
    m_summary = 0;
    ux_memset(m_bitmap, 0, size);

    ThreadConfig dc;
    ThreadConfig tc;
    u64 idle_stack = thread_stack(cfg->m_28);
    tc.entry = (void (*)(void *))scheduler_idle;
    tc.m_32 = idle_stack;
    tc.m_40 = 0;
    tc.m_48 = 0;
    tc.m_52 = 0;
    tc.m_56 = 0;
    tc.m_64 = 0;
    tc.m_75 = 0;
    tc.m_72 = 1;
    tc.m_16 = 0;
    tc.m_73 = 1;
    tc.arg = 0;
    tc.m_74 = 1;
    tc.m_24 = 0;
    m_idle.configure(&tc);
    m_idle.setBasePriority(g_scheduler.m_levels - g_scheduler.m_base - 1, 0);
    m_idle.terminate_self();

    dc.m_32 = thread_stack(cfg->m_stack_size);
    dc.entry = 0;
    dc.arg = 0;
    dc.m_16 = 0;
    dc.m_40 = 0;
    dc.m_48 = 0;
    dc.m_52 = 0;
    dc.m_56 = 0;
    dc.m_64 = 0;
    dc.m_72 = 0;
    dc.m_73 = 0;
    dc.m_75 = 0;
    dc.m_74 = 1;
    dc.m_24 = 0;
    m_daemon.configure(dc);
    m_daemon.setBasePriority(cfg->m_40, 0);
    m_daemon.terminate_self();
}

void scheduler_init(const CoreConfig *cfg)
{
    new (&g_scheduler) SchedulerImage(cfg);
}
