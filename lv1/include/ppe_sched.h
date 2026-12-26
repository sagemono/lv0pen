#ifndef LV1_PPE_SCHED_H
#define LV1_PPE_SCHED_H

extern char g_tls_start[], g_tls_run_queue[], g_tls_part_sched[];

class run_queue;

static inline run_queue *run_queue_at(void *partition)
{
    u64 a, b;
    ADDR_PAIR(a, b, g_tls_run_queue, g_tls_start);
    return (run_queue *)((char *)a + *(u64 *)((char *)partition + 40) - b);
}

class sched_entity : public auto_release_object {
public:
    sched_entity *m_next;
    sched_entity *m_prev;
    run_queue *volatile m_queue;
    lpar_ppe *m_lpar;
    int m_priority;
    int m_blocked;

    sched_entity(void *partition)
    {
        m_next = this;
        m_prev = this;
        m_queue = run_queue_at(partition);
    }
    virtual ~sched_entity() { }
    virtual void stop() = 0;
    virtual void start() = 0;
    bool queued() { return m_next != this; }
    inline void set_priority(int prio);
};

class run_queue {
public:
    void *m_partition;
    ppe_slot *m_slot;
    sched_entity *m_current;
    u64 m_bitmap;
    sched_entity *m_heads[64][2];
    sched_entity *m_idle;
    int m_disabled;

    sched_entity *head(int prio)
    {
        return (sched_entity *)((char *)(m_heads[0] + (prio << 1)) - 48);
    }
    void schedule();
    void remove(sched_entity *e);
    void push_back(sched_entity *e);
    void push_front(sched_entity *e);
    void enable();
};

inline void sched_entity::set_priority(int prio)
{
    if (!queued()) {
        m_priority = prio;
    } else if (__builtin_expect(m_priority != prio, 1)) {
        m_queue->remove(this);
        m_priority = prio;
        m_queue->push_back(this);
    }
}

class idle_entity : public sched_entity {
public:
    idle_entity(void *partition, int prio);
    void stop();
    void start();
};

#endif
