#include "ppe_context.h"
#include "cellos_std.h"
#include "addr_pair.h"

#include "ppe_sched.h"

static inline int leading_zeros(u64 v)
{
    int n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(v));
    return n;
}

struct empty_link {
    empty_link *next, *prev;
    empty_link() : next(this), prev(this) { }
};

__attribute__((used)) inline void run_queue::schedule()
{
    sched_entity *old = m_current;
    sched_entity *e = *(m_heads[0] + (leading_zeros(m_bitmap) << 1));
    if (__builtin_expect(old == e, 0))
        return;
    m_current = e;
    old->stop();
    e->start();
    lpar_ppe *p = e->m_lpar;
    if (p->m_tp[0] == 0)
        empty_link();
    ppe_slot_switch(m_slot, p);
}

__attribute__((used)) inline void run_queue::remove(sched_entity *e)
{
    int prio = e->m_priority;
    sched_entity *h = head(prio);
    sched_entity *prev = e->m_prev, *next = e->m_next;
    sched_entity *first = h->m_next, *last = h->m_prev;
    prev->m_next = next;
    next->m_prev = prev;
    e->m_prev = e;
    e->m_next = e;
    if (__builtin_expect(first == e, 1) && __builtin_expect(last == e, 0))
        m_bitmap &= ~(1UL << (63 - prio));
    e->release();
}

__attribute__((used)) inline void run_queue::push_back(sched_entity *e)
{
    int prio = e->m_priority;
    m_bitmap |= 1UL << (63 - prio);
    sched_entity *h = head(prio);
    e->m_prev = h;
    sched_entity *n = h->m_next;
    e->m_next = n;
    h->m_next = e;
    n->m_prev = e;
    e->add_ref();
}

void run_queue::push_front(sched_entity *e)
{
    int prio = e->m_priority;
    m_bitmap |= 1UL << (63 - prio);
    sched_entity *h = head(prio);
    e->m_next = h;
    sched_entity *p = h->m_prev;
    e->m_prev = p;
    h->m_prev = e;
    p->m_next = e;
    e->add_ref();
}

void fini_run_queue(void *)
{
    u64 a, b;
    ADDR_PAIR(a, b, g_tls_run_queue, g_tls_start);
}

class method_callback {
public:
    virtual ~method_callback() { }
    virtual void invoke() = 0;
};
class sched_target {
public:
    virtual ~sched_target() { }
};
class method_call : public method_callback {
public:
    sched_target *m_obj;
    void (sched_target::*m_fn)();

    method_call(sched_target *obj, void (sched_target::*fn)()) : m_obj(obj), m_fn(fn) { }
    void invoke() { (m_obj->*m_fn)(); }
};

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

template callback_node<method_callback>::callback_node(lf_list *, method_call *, sched_target *,
                                                       void (sched_target::*)());

void idle_entity::stop()
{
}

void idle_entity::start()
{
}

idle_entity::idle_entity(void *partition, int prio) : sched_entity(partition)
{
    m_lpar = 0;
    m_priority = prio;
    m_blocked = 0;
}

void init_run_queue(void *, void *partition)
{
    run_queue *q = run_queue_at(partition);
    if (q != 0) {
        q->m_partition = partition;
        q->m_slot = (ppe_slot *)lv1_scheduler((**(ppe_cpu ***)((char *)partition + 16))->id);
        q->m_current = 0;
        q->m_bitmap = 0;
        memset_stub(q->m_heads, 0, sizeof q->m_heads);
        q->m_idle = 0;
        q->m_disabled = 0;
        for (int i = 0; i < 64; i++) {
            sched_entity *h = q->head(i);
            h->m_next = h;
            h->m_prev = h;
        }
    }
}

void run_queue::enable()
{
    if (rw_spin_lock::fetch_add((volatile u32 *)&m_disabled, (u32)-1) != 1)
        return;
    spin_lock::lock g(*(spin_lock **)m_idle->m_queue);
    m_idle->set_priority(63);
    m_idle->m_queue->schedule();
}

#include "unit_counter.h"
static second_unit s_second_unit;
