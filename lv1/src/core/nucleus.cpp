#include "cellos_core.h"

int interrupt_priority(u32 irq);
int interrupt_pending();
void interrupt_end(u32 irq);
void interrupt_set_priority(u32 prio);
void platform_2b2de0();
void platform_2b2f04();
void platform_2b2f10();
void platform_2e5c1c();
u64 timer_read_tb();

class TimerQueue;
TimerQueue *timer_queue();
void timer_queue_arm(TimerQueue *q);

class iic {
public:
    void set_priority(int priority);
};
struct core_context_data {
    char pad[0x630];
    iic *m_iic;
};
extern __thread core_context_data t_context_data;

core_hooks g_core_hooks;

void core_assert(const char *, int, const char *, ...)
{
}

u32 lowest_bit32(u32 v)
{
    return 31 - __builtin_clz(v & -v);
}

u32 lowest_bit(u64 v)
{
    return 63 - __builtin_clzl(v & -v);
}

ThreadContext *current_context()
{
    return g_core_hooks.current;
}

bool register_ipi(short irq, u64 arg, u8 flag)
{
    return 0;
}

bool unregister_ipi(short irq)
{
    return 0;
}

void core_platform_2b2de0()
{
    platform_2b2de0();
}

u32 set_priority_ceiling(u32 prio, core_status *st)
{
    core_hooks *n = &g_core_hooks;
    if (n->m_max_priority < prio) {
        if (st != 0)
            st->set_code(8);
        return ~0u;
    }
    if (st != 0)
        st->set_code(0);
    u32 s = nucleus_lock();
    u32 old = n->m_ceiling;
    u32 floor = ((HandlerBase *)n->m_active)->m_next->m_priority;
    if (floor < n->m_base_priority)
        floor = n->m_base_priority;
    n->m_ceiling = prio < floor ? floor : prio;
    interrupt_set_priority(n->m_ceiling);
    nucleus_unlock(s);
    return old;
}

u32 set_thread_ceiling(Thread *t)
{
    if (t == 0)
        return set_priority_ceiling(0, 0);
    int prio = t->m_priority;
    if (prio < 0)
        return set_priority_ceiling(-prio, 0);
    return set_priority_ceiling(0, 0);
}

void arm_timer_queue()
{
    timer_queue_arm(timer_queue());
}

void core_platform_2b2f04()
{
    platform_2b2f04();
}

void core_platform_2b2f10()
{
    platform_2b2f10();
}

void core_platform_2e5c1c()
{
    platform_2e5c1c();
}

u64 get_timebase()
{
    return timer_read_tb();
}

bool register_handler(u32 irq, HandlerBase *h)
{
    bool ok = false;
    if (interrupt_priority(irq) == 0)
        return ok;
    u32 s = nucleus_lock();
    HandlerBase **slot = &g_core_hooks.m_handlers[(short)irq];
    if (*slot == 0) {
        *slot = h;
        ok = true;
    }
    nucleus_unlock(s);
    return ok;
}

int unregister_handler(u32 irq)
{
    if (interrupt_priority(irq) == 0)
        return 0;
    core_hooks *n = &g_core_hooks;
    if (n->m_handlers[(short)irq] == 0)
        return 1;
    u32 s = nucleus_lock();
    n->m_handlers[(short)irq] = 0;
    nucleus_unlock(s);
    return 1;
}

u64 dispatch_interrupt(u64 arg)
{
    int irq = interrupt_pending();
    if (irq < 0)
        return arg;
    if (irq == 0)
        t_context_data.m_iic->set_priority(0);
    core_hooks *n = &g_core_hooks;
    HandlerBase *h = n->m_handlers[irq];
    if (h == 0) {
        interrupt_end(irq);
        return arg;
    }
    u64 r = n->on_interrupt(h);
    HandlerBase *pos = ((HandlerBase *)n->m_active)->m_next;
    HandlerBase *head = (HandlerBase *)n->m_active;
    if (pos == head) {
        n->m_88 = arg;
    } else {
        while (pos->m_priority > h->m_priority) {
            pos = pos->m_next;
            if (pos == head)
                break;
        }
        arg = r;
    }
    HandlerBase *prev = pos->m_prev;
    h->m_next = pos;
    h->m_prev = prev;
    pos->m_prev = h;
    h->m_prev->m_next = h;
    return arg;
}

SchedulerConfig::SchedulerConfig()
    : m_0(0), m_4(0), m_8(8192), m_12(0), m_16(0)
{
}

class PagePool {
public:
    static u64 realAddress(u64 size, u64 align);
};

class ppe_context {
public:
    void check_pending_if_idle();
};

class Nucleus {
public:
    __attribute__((used)) Nucleus(const SchedulerConfig &cfg)
    {
        m_96 = cfg.m_0;
        m_max_priority = cfg.m_4;
        m_handlers = (HandlerBase **)PagePool::realAddress((u64)cfg.m_0 * 8, 8);
        for (u32 i = 0; i < cfg.m_0; i++)
            m_handlers[i] = 0;
        HandlerBase *a = &m_active;
        current = 0;
        m_88 = 0;
        a->m_next = a;
        a->m_prev = a;
        a->m_priority = 0;
        context_kinds_init();
    }

    u64 m_hooks[9];
    HandlerBase **m_handlers;
    ThreadContext *current;
    u64 m_88;
    u32 m_96;
    u32 m_max_priority;
    HandlerBase m_active;
};

void nucleus_boot()
{
    CoreConfig cfg;
    ((ppe_context *)&t_context_data)->check_pending_if_idle();
    platform_configure(&cfg);
    page_pool_init(g_core_memory, g_core_memory_size);
    new (&g_core_hooks) Nucleus(cfg);
    core_boot(&cfg);
}
