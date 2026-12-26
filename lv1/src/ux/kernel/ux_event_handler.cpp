#include "ux_fs.h"
#include "ux_event_handler.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

class ux_irq_thread;
struct irq_slot {
    bool used;
    ux_irq_thread *handler;
};
struct irq_table {
    irq_slot m_slots[64];

    irq_table();
    long allocate(ux_irq_thread *h, long want);
    ux_irq_thread *get(long slot);
    void release(long slot);
};
extern irq_table *g_irq_table;

irq_table::irq_table()
{
    ux_memset(this, 0, sizeof *this);
    m_slots[0].used = 1;
    g_irq_table = this;
}

struct ux_irq_lock;
extern ux_irq_lock g_irq_lock;
unsigned int ux_irq_lock_acquire(ux_irq_lock *l);
void ux_irq_lock_release(ux_irq_lock *l, unsigned int state);

struct core_thread_params {
    void (*entry)(long);
    long arg;
    int priority;
    u64 m18;
    u64 stack;
    u64 m28;
    int m30;
    int m34;
    u64 m38;
    u64 m40;
    u8 b48, b49, b4a, b4b;
};
class core_thread {
public:
    core_thread();
    virtual ~core_thread();
    void start(core_thread_params *p);
    char m_pad[976 - 8];
};
class core_interrupt {
public:
    core_interrupt(short slot, long flags);
    virtual ~core_interrupt();
    void attach(core_thread *t);
    void detach();
    char m_pad[48 - 8];
};

struct ss_request {
    u64 args[4];
    u64 m20;
    u64 m28;
    u64 m30;
    u64 m38;
};
struct ss_result {
    int status;
    u64 out[2];
};
long ss_call(u64 handle, ss_request *req, ss_result *res);

int irq_outlet_create(u64 *outlet);
void irq_outlet_destroy(u64 outlet);
int irq_outlet_connect(long line, u64 outlet);

int ss_channel::call(const u8 *const *args, u64 *out)
{
    u64 v[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < 4; i++) {
        if (i == 0)
            __builtin_memcpy((char *)&v[0] + 4, args[0], 4);
        else
            __builtin_memcpy(&v[i], args[i], 8);
    }
    ss_request req;
    req.args[0] = v[0];
    req.args[1] = v[1];
    req.args[2] = v[2];
    req.args[3] = v[3];
    req.m20 = 0;
    req.m28 = 0;
    req.m30 = v[2];
    req.m38 = v[3];
    ss_result res;
    res.status = 0;
    res.out[0] = 0;
    res.out[1] = 0;
    if (ss_call(m_handle, &req, &res) != 0)
        return -1;
    out[0] = res.out[0];
    out[1] = res.out[1];
    return 0;
}

long irq_table::allocate(ux_irq_thread *h, long want)
{
    if (want != 0) {
        if (m_slots[want].used)
            return 0;
        m_slots[want].handler = h;
        m_slots[want].used = 1;
        return want;
    }
    for (long i = 0; i < 64; i++)
        if (!m_slots[i].used) {
            m_slots[i].used = 1;
            m_slots[i].handler = h;
            return i;
        }
    return 64;
}

ux_irq_thread *irq_table::get(long slot)
{
    return m_slots[slot].handler;
}

void irq_table::release(long slot)
{
    m_slots[slot].used = 0;
}

int irq_thread_status(ux_irq_thread *h)
{
    if (h == 0)
        return 13;
    int status = h->m_status;
    if (status != 0)
        delete h;
    return status;
}

void irq_thread_release(ux_irq_thread *)
{
}

static void irq_thread_entry(long slot)
{
    ux_irq_lock *l = &g_irq_lock;
    unsigned int state = ux_irq_lock_acquire(l);
    g_irq_table->get(slot)->handle();
    ux_irq_lock_release(l, state);
}

ux_irq_thread::~ux_irq_thread()
{
    if (m_irq != 0) {
        if (m_thread != 0) {
            m_irq->detach();
            delete m_thread;
            if (m_stack != 0)
                std::free((void *)m_stack);
        }
        delete m_irq;
    }
    irq_table *t = g_irq_table;
    if ((u64)(m_slot - 1) < 63) {
        t->release(m_slot);
        m_slot = -1;
    }
}

ux_irq_thread::ux_irq_thread(long slot)
    : m_status(-1), m_slot(-1), m_process(0), m_irq(0), m_thread(0), m_stack(0)
{
    m_slot = g_irq_table->allocate(this, slot);
    if ((u64)(m_slot - 1) > 62) {
        m_status = 13;
        return;
    }
    core_status st(0, 0);
    m_irq = new (std::nothrow) core_interrupt(m_slot, 0);
    if (m_irq != 0) {
        m_thread = new (std::nothrow) core_thread;
        if (m_thread != 0) {
            m_stack = (u64)std::malloc(4096);
            if (m_stack != 0) {
                core_thread_params p;
                p.entry = irq_thread_entry;
                p.arg = m_slot;
                p.priority = 0;
                p.m18 = 0;
                p.stack = (m_stack + 4065) & ~15UL;
                p.m28 = 0;
                p.m30 = 0;
                p.m34 = 0;
                p.m38 = 0;
                p.m40 = 0;
                p.b48 = 1;
                p.b49 = 1;
                p.b4a = 1;
                p.b4b = 0;
                m_thread->start(&p);
                m_irq->attach(m_thread);
                m_status = 0;
                return;
            }
        }
    }
    m_status = 13;
}

void ux_event_handler::handle()
{
    m_process->signal(m_signal);
}

ux_event_handler::~ux_event_handler()
{
    if (m_outlet != 0)
        irq_outlet_destroy(m_outlet);
}

ux_event_handler::ux_event_handler(int sig, long slot)
    : ux_irq_thread(slot), m_outlet(0), m_signal(sig)
{
    if (m_status != 0)
        return;
    m_process = current_pthread()->m_process;
    if (irq_outlet_create(&m_outlet) != 0 || irq_outlet_connect(63 - m_slot, m_outlet) != 0)
        m_status = 13;
    else
        m_status = 0;
}
