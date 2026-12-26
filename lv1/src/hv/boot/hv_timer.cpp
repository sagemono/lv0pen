#define HV_TIMER_UNIT
#include "ppe_context.h"
#include "io_irq.h"
#include "outlet_listener.h"
#include "console.h"

struct sw_timer {
    long deadline;
    void (*fn)(void *);
    void *arg;
    int state;
    sw_timer *next;

    sw_timer(u64 d, void (*f)(void *), void *a) : deadline(d), fn(f), arg(a), state(0), next(0) { }
    static void *operator new(unsigned long, void *p) { return p; }
    ~sw_timer() { }
};

struct sw_timer_list : sw_timer {
    spin_lock *m_lock;
    hv_timers *m_timers;
    u64 *m_hdec_deadline;

    sw_timer_list(void *, partition_ppe *partition);
};

class timer_object : public auto_release_object {
public:
    virtual ~timer_object() = 0;
};
timer_object::~timer_object() { }

void sw_timer_init(void *t, u64 deadline, void (*fn)(), void *arg)
{
    new (t) sw_timer(deadline, (void (*)(void *))fn, arg);
}

void sw_timer_fini(void *t)
{
    ((sw_timer *)t)->~sw_timer();
}

void timer_unset(void *)
{
    abort();
}

void sub_2CA8CC()
{
}

void *sub_3AEF48(void *sched, void (*fn)(sw_timer_list *), sw_timer_list *arg);
void timer_list_interrupt(sw_timer_list *l);

sw_timer_list::sw_timer_list(void *, partition_ppe *partition)
    : sw_timer(0x7FFFFFFFFFFFFFFFUL, timer_unset, 0)
{
    m_lock = (spin_lock *)partition;
    m_timers = (hv_timers *)lv1_scheduler(partition->m_cpus[0]->id);
    m_hdec_deadline = (u64 *)sub_3AEF48(m_timers, timer_list_interrupt, this);
    next = this;
}

static inline void rearm(sw_timer_list *l)
{
    *l->m_hdec_deadline = l->next->deadline;
    l->m_timers->set_hdec();
}

void timer_list_add(void *list, void *timer)
{
    sw_timer_list *l = (sw_timer_list *)list;
    sw_timer *t = (sw_timer *)timer;
    long d = t->deadline;
    spin_lock::lock g(l->m_lock);
    sw_timer *prev = l, *cur = l->next;
    while (cur->deadline < d) {
        prev = cur;
        cur = cur->next;
    }
    prev->next = t;
    t->next = cur;
    t->state = 1;
    rearm(l);
}

static inline void release_early(spin_lock::lock &g, spin_lock *l)
{
    u32 msr = g.m_msr;
    __asm__ volatile("lwsync" ::: "memory");
    l->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
    g.m_held = false;
}

static inline void acquire_again(spin_lock::lock &g)
{
    *(volatile bool *)&g.m_held = true;
    g.acquire_internal();
}

void timer_list_expire(sw_timer_list *l)
{
    for (;;) {
        {
            spin_lock::lock g(l->m_lock);
            u64 tb;
            do
                __asm__ volatile("mftb %0" : "=r"(tb));
            while (__builtin_expect((u32)tb == 0, 0));
            sw_timer *t = l->next;
            if (t->deadline <= (long)tb) {
                l->next = t->next;
                t->state = 0;
                release_early(g, l->m_lock);
                t->fn(t->arg);
                acquire_again(g);
                continue;
            }
        }
        rearm(l);
        return;
    }
}

void timer_list_interrupt(sw_timer_list *l)
{
    timer_list_expire(l);
}

int timer_list_remove(void *list, void *timer)
{
    sw_timer_list *l = (sw_timer_list *)list;
    sw_timer *t = (sw_timer *)timer;
    spin_lock::lock g(l->m_lock);
    int queued = t->state == 1;
    if (queued) {
        sw_timer *p = l;
        for (sw_timer *cur = l->next; cur != t; cur = cur->next) {
            if (cur == l)
                return queued;
            p = cur;
        }
        p->next = t->next;
        t->state = 0;
        rearm(l);
    }
    return queued;
}

void outlet_listener::rearm()
{
}

class call_callback {
public:
    virtual ~call_callback() { }
    virtual void invoke() = 0;
};

void invoke_callback(call_callback *c)
{
    c->invoke();
}

void outlet_listener::fire()
{
    io_irq_outlet *o = (io_irq_outlet *)m_outlet.owner;
    int has = __builtin_expect(o != 0, 1);
    if (has && __builtin_expect(o->m_count >> 2 != 0, 1))
        io_irq_outlet_raise(o);
}
