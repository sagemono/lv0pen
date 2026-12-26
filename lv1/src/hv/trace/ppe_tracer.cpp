#include "ppe_tracer.h"
#include "loader_param.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define TRACER_BUSY             0x708C0769777C6301UL
#define TRACER_NOT_STARTED      0x708C0769777C6302UL
#define TRACER_NO_TARGET        0x708C0769777C6303UL
#define TRACER_PERIOD_TOO_SHORT 0x708C0769777C6304UL
#define TRACER_PERIOD_TOO_LONG  0x708C0769777C6305UL

u64 lv1_scheduler(unsigned int cpu);
void hv_timers__set_hdec(u64 timers);
u64 *make_cpu_timer(u64 cpu, void (*fn)(periodic_tracer *), void *arg);
unsigned int sub_2BF2F4();
int sub_2BF2FC();

struct hv_cpus {
    char pad0[0x20];
    char **tls;
    char pad28[0x40 - 0x28];
    tracer_owner *owner;
};
struct hv_thread_state {
    char pad0[0x5d8];
    hv_cpus *cpus;
    char pad5e0[0x630 - 0x5e0];
    iic *m_iic;
    char pad638[0x72d - 0x638];
    u8 cpu;
};
extern __thread hv_thread_state t_hv_thread;

static inline u64 tls_of(u64 tp)
{
    u64 a;
    __asm__("add %0,%1,t_hv_thread@tls" : "=r"(a) : "b"(tp));
    return a;
}

periodic_tracer *g_periodic_tracer;
periodic_tracer *g_running_tracer;

static inline u64 time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (tb == 0);
    return tb;
}

static inline u64 atomic_and(u64 *p, u64 mask)
{
    u64 old, t;
    __asm__ volatile("1: ldarx %0,0,%2\n\tand %1,%0,%3\n\tstdcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(p), "r"(mask) : "cr0", "memory");
    return old;
}

static inline bool alive(auto_release_object *o)
{
    return o != 0 && (o->m_count >> 2) != 0;
}

static inline auto_release_object *live(auto_release_object *o)
{
    if (__builtin_expect(o == 0, 0) || __builtin_expect((o->m_count >> 2) == 0, 0))
        return 0;
    return o;
}

u64 periodic_tracer::watch_target()
{
    if (m_node != 0)
        return 4;
    auto_release_object *t = m_target.owner;
    if (!alive(t))
        return 3;
    event_callback_node *n = new (sizeof(member_event_callback<periodic_tracer>))
        event_callback_node((lf_list *)((char *)t + 0x70), (member_event_callback<periodic_tracer> *)0,
                            this, &periodic_tracer::on_event);
    m_node = n;
    return n == 0;
}

u64 periodic_tracer::set_frequency(u64 period)
{
    spin_lock::lock g(&m_lock);
    u64 r = 5;
    if (__builtin_expect(m_state == 1, 1)) {
        if (__builtin_expect((long)m_min_period > (long)period, 0))
            r = TRACER_PERIOD_TOO_SHORT;
        else {
            r = 0;
            m_period = period;
        }
    }
    return r;
}

void periodic_tracer_tick(periodic_tracer *t);

periodic_tracer::periodic_tracer(tracer_owner *owner)
    : m_state(0), m_owner(owner), m_period(0), m_min_period(0), m_default_period(0)
{
    m_timer = make_cpu_timer(lv1_scheduler(owner->cpu), periodic_tracer_tick, this);
    tracer_buffer **b = m_buffers;
    b[0] = 0;
    m_running = 0;
    m_pending = 0;
    b[1] = 0;
    m_target.owner = 0;
    m_node = 0;
    u64 tb_clk = 0;
    loader_param_get(loader_params(), "be.0.tb_clk", &tb_clk);
    m_min_period = tb_clk / 500000;
    m_default_period = tb_clk / 1000;
    m_period = tb_clk / 1000;
}

void periodic_tracer_init()
{
    tracer_owner *owner = t_hv_thread.cpus->owner;
    g_periodic_tracer = new (std::nothrow) periodic_tracer(owner);
}

u64 periodic_tracer::set_target(auto_release_object *t)
{
    spin_lock::lock g(&m_lock);
    auto_release_object *cur = m_target.owner;
    if (!alive(cur))
        cur = 0;
    if (cur == t)
        return 0;
    if (m_target.owner != 0) {
        if (alive(m_target.owner))
            return 2;
        m_target.owner->detach(&m_target);
    }
    if (t != 0)
        t->attach(&m_target);
    m_state = 1;
    return watch_target();
}

void periodic_tracer_poll(u64 *frame)
{
    periodic_tracer *t = g_running_tracer;
    if (__builtin_expect(t == 0, 0))
        return;
    unsigned int cpu = t_hv_thread.cpu;
    u64 bit = 1UL << cpu;
    u64 old = atomic_and(&t->m_pending, ~bit);
    if (__builtin_expect((old & bit) != 0, 0)) {
        tracer_buffer *b = t->m_buffers[cpu];
        if (__builtin_expect(b != 0, 1))
            b->sample((u64 *)&t_hv_thread);
    }
}

u64 periodic_tracer::stop(spin_lock::lock &held, unsigned int cpu, u64 *count, u64 *overflow)
{
    if (__builtin_expect(live(m_target.owner) == 0, 0))
        return TRACER_NO_TARGET;
    tracer_buffer *b = m_buffers[cpu];
    if (__builtin_expect(b == 0, 0))
        return TRACER_NOT_STARTED;
    tracer_buffer *old = m_buffers[cpu];
    m_buffers[cpu] = 0;
    if (old != 0)
        old->release();
    u64 bit = 1UL << cpu;
    m_running &= ~bit;
    atomic_and(&m_pending, ~bit);
    if (m_running == 0) {
        if (m_owner->cpu < sub_2BF2F4())
            g_running_tracer = 0;
        u64 c = lv1_scheduler(m_owner->cpu);
        *m_timer = 0x7FFFFFFFFFFFFFFFUL;
        hv_timers__set_hdec(c);
        m_state = 1;
    }
    {
        spin_lock::lock g(&b->m_lock);
        if (count != 0) {
            *count = b->m_count;
            *overflow = b->m_overflow;
        }
    }
    b->release_segment();
    return 0;
}

void periodic_tracer::stop_all()
{
    spin_lock::lock g(&m_lock);
    if (m_state == 0)
        return;
    m_running = 0;
    u64 c = lv1_scheduler(m_owner->cpu);
    *m_timer = 0x7FFFFFFFFFFFFFFFUL;
    hv_timers__set_hdec(c);
    for (unsigned int i = 0; i < (unsigned int)sub_2BF2FC(); i++)
        stop(g, i, 0, 0);
    event_callback_node *n = m_node;
    if (n != 0) {
        auto_release_object *t = m_target.owner;
        if (alive(t)) {
            ((lf_list *)((char *)t + 0x70))->remove(n);
            m_node = 0;
        }
    }
    if (m_target.owner != 0)
        m_target.owner->detach(&m_target);
    m_state = 0;
}

void periodic_tracer::on_event(void *, int event)
{
    if (event == 5)
        stop_all();
}

u64 periodic_tracer::start(unsigned int cpu, tracer_config *c)
{
    spin_lock::lock g(&m_lock);
    if (!alive(m_target.owner))
        return TRACER_NO_TARGET;
    if (m_buffers[cpu] != 0)
        return TRACER_BUSY;
    if (c->counters != 0 && m_default_period > m_period)
        return TRACER_PERIOD_TOO_LONG;
    u64 status = 0;
    tracer_buffer *b = new (std::nothrow) tracer_buffer(&status, c);
    if (b != 0)
        b->add_ref();
    tracer_buffer *old = m_buffers[cpu];
    m_buffers[cpu] = b;
    if (old != 0)
        old->release();
    if (m_buffers[cpu] == 0)
        return 1;
    if (status != 0) {
        old = m_buffers[cpu];
        m_buffers[cpu] = 0;
        if (old != 0)
            old->release();
        return status;
    }
    u64 running = m_running;
    if (running == 0) {
        u64 ctx = lv1_scheduler(m_owner->cpu);
        *m_timer = time_base() + m_period;
        hv_timers__set_hdec(ctx);
        if (m_owner->cpu < sub_2BF2F4())
            g_running_tracer = g_periodic_tracer;
        running = m_running;
    }
    m_state = 2;
    m_running = running | (1UL << cpu);
    return 0;
}

void periodic_tracer_tick(periodic_tracer *t)
{
    if (t == 0)
        return;
    swap_pointer((u64 **)&t->m_pending, (u64 *)t->m_running);
    if (t->m_running != 0) {
        u64 ctx = lv1_scheduler(t->m_owner->cpu);
        *t->m_timer = time_base() + t->m_period;
        hv_timers__set_hdec(ctx);
    }
    hv_cpus *cpus = t_hv_thread.cpus;
    int self = t_hv_thread.cpu;
    int n = sub_2BF2FC();
    for (int i = 0; i != n; i++)
        if (__builtin_expect(self != i, 1) && __builtin_expect(t->m_buffers[i] != 0, 1))
            ((hv_thread_state *)tls_of(cpus->tls[i]))->m_iic->set_priority(0);
    u64 cpu = t_hv_thread.cpu;
    u64 bit = 1UL << cpu;
    u64 old = atomic_and(&t->m_pending, ~bit);
    if ((old & bit) != 0) {
        tracer_buffer *b = t->m_buffers[cpu & 0xff];
        if (__builtin_expect(b != 0, 1))
            b->sample((u64 *)&t_hv_thread);
    }
}
