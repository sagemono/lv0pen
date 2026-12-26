#include "post.h"
#include "console.h"
#include "ppe_context.h"
#include "cellos_std.h"
#include "hvcall_record.h"
#include "logger.h"
#include "addr_pair.h"

extern char g_tls_start[], g_tls_run_queue[];

static inline char *run_queue_of(u64 base)
{
    u64 a, b;
    ADDR_PAIR(a, b, g_tls_run_queue, g_tls_start);
    return (char *)(a + base - b);
}

int sub_2BF314();

class run_queue;

class sched_entity : public auto_release_object {
public:
    sched_entity *m_next;
    sched_entity *m_prev;
    run_queue *m_queue;
    lpar_ppe *m_lpar;
    int m_priority;
    int m_blocked;

    sched_entity() { m_next = m_prev = this; }
    virtual ~sched_entity();
    virtual void stop() = 0;
    virtual void start() = 0;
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

    sched_entity *head(int prio) { return (sched_entity *)((char *)this + 16 * prio - 16); }
    void push_back(sched_entity *e)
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
    void enable();
};

class idle_entity : public sched_entity {
public:
    idle_entity(void *partition, int prio)
    {
        m_queue = (run_queue *)run_queue_of(*(u64 *)((char *)partition + 40));
        m_priority = prio;
        m_blocked = 0;
        m_lpar = 0;
    }
    void stop();
    void start();
};

class method_callback {
public:
    virtual ~method_callback();
    virtual void invoke() = 0;
};
class method_call : public method_callback {
public:
    run_queue *m_obj;
    void (run_queue::*m_fn)();

    method_call(run_queue *obj, void (run_queue::*fn)()) : m_obj(obj), m_fn(fn) { }
    void invoke();
};

class callback_entity : public auto_release_object {
public:
    u64 m_next;
    method_call m_call;

    callback_entity(run_queue *q) : m_call(q, &run_queue::enable) { m_next = 0; }
    ~callback_entity();
    static void *operator new(unsigned long n)
    {
        void *p = std::malloc(n);
        if (p == 0)
            abend_memory_shortage();
        return p;
    }
};

void run_queue_init()
{
    ppe_context *ctx = current_context();
    if (ctx->m_cpu != 0)
        return;
    char *part = (char *)ctx->m_owner->m_partition;
    run_queue *q = (run_queue *)run_queue_of(*(u64 *)(part + 40));
    q->m_disabled = sub_2BF314();
    idle_entity *idle = new (std::nothrow) idle_entity(ctx->m_owner->m_partition, 0);
    q->m_idle = idle;
    if (idle == 0)
        abend_memory_shortage();
    spin_lock::lock g((spin_lock *)part);
    sched_entity *e = q->m_idle;
    q->m_current = e;
    e->m_lpar = ctx->m_owner;
    if (--e->m_blocked == -1)
        e->m_queue->push_back(e);
    lpar_ppe *owner = ctx->m_owner;
    owner->m_list.push((lf_node *)new callback_entity(q));
}

u64 not_implemented();
extern u64 g_hvcall_entries[256];
extern hvcall_record g_hvcall_records[];
extern hvcall_record g_hvcall_records_end[];

void hvcall_records_init()
{
    memset_stub(g_hvcall_entries, 0, sizeof g_hvcall_entries);
    for (hvcall_record *r = g_hvcall_records; r < g_hvcall_records_end; r++) {
        if (r->number > 255) {
            console_puts("GOPI#");
            put_long(r->number);
            console_puts("\n");
            abend("invalid GOPI number");
        }
        u64 n = r->number;
        if (g_hvcall_entries[n] != 0) {
            console_puts("GOPI#");
            put_long(r->number);
            console_puts("\n");
            abend("a conflict is detected");
        }
        u64 h = (u64)r->handler;
        if (h & 1)
            g_hvcall_entries[n] = *(u64 *)(h & ~1UL) | 1;
        else
            g_hvcall_entries[n] = *(u64 *)h;
    }
    for (int i = 0; i < 256; i++)
        if (g_hvcall_entries[i] == 0)
            g_hvcall_entries[i] = *(u64 *)(void *)not_implemented;
}

void run_static_constructors()
{
    for (ctor_fn *p = s12_ctors_start; p != s12_ctors_end; p++)
        (*p)();
}

void print_boot_banner()
{
    console_puts("Cell OS SDK4.9.3 000");
    console_puts(" (");
    console_puts("release build: r50774 2026_01_08_122000");
    console_puts(")\n");
    console_puts("Copyright 2026 Sony Computer Entertainment Inc.");
    console_puts("\n");
    console_puts("revision: ");
    console_puts("50772");
    console_puts("\n");
    console_puts("date:     ");
    console_puts("Thu Jan  8 15:02:48 JST 2026");
    console_puts("\n");
}
