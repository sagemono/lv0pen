#define SPIN_LOCK_LATE_LOCK
#define SPIN_LOCK_PLAIN_DTOR
#include "io_irq.h"
#include "section.h"
#include "heap.h"

extern "C" void *memset(void *, int, unsigned long) __asm__("_Z11memset_stubPvim");

void sub_315470(io_irq_table *t);

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

struct table_call {
    io_irq_table *m_table;
    void (io_irq_table::*m_fn)(io_irq_outlet *, int);
    int m_irq;

    void operator()(io_irq_outlet *o) { (m_table->*m_fn)(o, m_irq); }
};
class table_callback : public irq_callback {
public:
    table_call m_call;

    table_callback(io_irq_table *t, void (io_irq_table::*fn)(io_irq_outlet *, int), int irq)
    {
        m_call.m_table = t;
        m_call.m_fn = fn;
        m_call.m_irq = irq;
    }
    void invoke(void *source, bool *)
    {
        m_call((io_irq_outlet *)source);
    }
};

class outlet_callback : public irq_callback {
public:
    int m_irq;
    char *m_owner;

    outlet_callback(int irq, char *owner) : m_irq(irq), m_owner(owner) { }
    void invoke(void *, bool *)
    {
        if (m_owner == g_io_irq_owner)
            g_io_irq_table->disconnect(m_irq);
    }
};

irq_handler_list::irq_handler_list()
{
}

irq_handler_list::~irq_handler_list()
{
}

void io_irq_table::init_hardware()
{
    write32(0x8FF0, 0);
    write32(0x8FF0, 0x10001);
    write32(0x88000, 0);
    __asm__ volatile("mr 1,1");
    while ((read32(0x8FF0) & 0x10000) == 0)
        ;
    __asm__ volatile("mr 2,2");
    for (int i = 0; i < 64; i++)
        *(m_priority + i) = 1;
    sub_315470(this);
    write32(0x8508, 1);
    write32(0x8004, 1);
    write32(0x8444, 1);
    for (u64 s = m_special; s != 0; s &= s - 1) {
        int irq = 63 - __builtin_clzl(s & -s);
        write32(0x80C0, special_mode(irq));
        if (irq > 31)
            write32(0x8400, 1UL << (irq - 32));
        else
            write32(0x8404, 1UL << irq);
    }
}

void io_irq_table::stop()
{
    write32(0x8444, 0);
    write32(0x8004, 0);
}

static void on_partition_event(lpar *p, int event);

io_irq_table::io_irq_table(u64 *status, char *regs)
    : m_lock(), m_regs(regs), m_masked(0), m_outlets(), m_handlers(), m_config(),
      m_priority(), m_special(0)
{
    memset_stub(m_config, 0, sizeof m_config);
    memset_stub(m_priority, 0, sizeof m_priority);
    memset_stub(m_on_connect, 0, sizeof m_on_connect);
    memset_stub(m_on_eoi, 0, sizeof m_on_eoi);
    memset_stub(m_reserved, 0, sizeof m_reserved);
    new (sizeof(partition_function))
        partition_callback_node(&g_partition_callbacks, (partition_function *)0, on_partition_event);
    init_hardware();
}

void io_irq_table::on_connect(io_irq_outlet *o, int irq)
{
    ppe_thread *t = o->m_plug->m_target->m_thread;
    be_node *n = t->m_unit->m_node;
    spin_lock::lock g(&m_lock);
    route_source(irq, n, t->m_thread);
    if ((pending() | m_masked) >> irq & 1)
        io_irq_outlet_raise(o);
    else
        unmask_source(irq);
}

static inline io_irq_outlet *as_io_irq_outlet(lpar_object *o)
{
    if (o != 0 && o->m_class == g_io_irq_outlet_class)
        return (io_irq_outlet *)o;
    return 0;
}

long lv1_destruct_io_irq_outlet(u64 id)
{
    hvcall_gate gate;
    io_irq_outlet *o = as_io_irq_outlet(find_object(id));
    if (__builtin_expect(o != 0, 1)) {
        bool valid;
        {
            spin_lock::lock g(&o->m_lock);
            __asm__("" : "+m"(g));
            valid = o->m_valid;
        }
        bool owned = valid && __builtin_expect(o->m_owner == g_io_irq_owner, 1);
        if (owned) {
            long rc = io_irq_outlet_destroy(o);
            if (rc == 0)
                return 0;
            if (rc != 0x96095A03)
                return (u32)LV1_INTERNAL_ERROR;
        }
    }
    return LV1_STATUS(1, LV1_NO_ENTRY);
}

long io_irq_table::disconnect(int irq)
{
    spin_lock::lock g(&m_lock);
    if (outlet(irq) == 0)
        return 3;
    m_masked &= ~(1UL << irq);
    mask_source(irq);
    outlet(irq)->m_on_connect.remove(m_on_connect[irq]);
    outlet(irq)->m_on_eoi.remove(m_on_eoi[irq]);
    m_outlets[irq].set(0);
    return 0;
}

static void on_partition_event(lpar *p, int event)
{
    if (event == 3) {
        io_irq_table *t = g_io_irq_table;
        u64 id = p->m_entry.m_id;
        for (int irq = 0; irq != 64; irq++) {
            io_irq_outlet *o = t->outlet(irq);
            if (o != 0 && o->m_lpar->m_entry.m_id == id)
                t->disconnect(irq);
        }
    }
}

long io_irq_table::connect(int irq, io_irq_outlet *o)
{
    spin_lock::lock g(&m_lock);
    if (__builtin_expect(outlet(irq) != 0, 0) || __builtin_expect(m_handlers[irq].m_ptr != 0, 0))
        return 0xFE8FFD01;
    m_on_connect[irq] = new (sizeof(table_callback))
        irq_callback_node(&o->m_on_connect, (table_callback *)0, this, &io_irq_table::on_connect, irq);
    m_on_eoi[irq] = new (sizeof(table_callback))
        irq_callback_node(&o->m_on_eoi, (table_callback *)0, this, &io_irq_table::on_eoi, irq);
    m_outlets[irq].set(o);
    return 0;
}

long lv1_construct_io_irq_outlet(u64 irq)
{
    hvcall_gate gate;
    io_irq_table *t = g_io_irq_table;
    lpar *p = t_partition;
    if (__builtin_expect(irq > 63, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 status = 0;
    io_irq_outlet *o = new (std::nothrow) io_irq_outlet(&status, p, g_io_irq_owner);
    if (o == 0 || __builtin_expect(status != 0, 0))
        return (u32)LV1_RESOURCE_SHORTAGE;
    new (sizeof(outlet_callback))
        irq_callback_node(&o->m_on_destroy, (outlet_callback *)0, irq, g_io_irq_owner);
    status = t->connect(irq, o);
    if (__builtin_expect(status != 0, 0))
        return LV1_STATUS(1, LV1_DUPLICATE_ENTRY - 2);
    lpar_object **slot = (lpar_object **)&p->m_objects.at(o->m_entry.m_id);
    if (o != 0)
        o->add_ref();
    lpar_object *old = swap_pointer(slot, (lpar_object *)o);
    if (old != 0)
        old->release();
    t_hv_thread.out[0] = o->m_entry.m_id;
    return 0;
}

void io_irq_dispatch(void *, void *, io_irq_table *t)
{
    bool done;
    do {
        u64 fresh;
        {
            spin_lock::lock g(&t->m_lock);
            u64 pending = (u64)t->read32(0x8100) << 32 | t->read32(0x8104);
            t->write32(0x8084, 7);
            u64 masked = t->m_masked;
            fresh = pending & ~masked;
            t->m_masked = pending | masked;
            for (u64 s = fresh; s != 0; s &= s - 1)
                t->mask_source(63 - __builtin_clzl(s & -s));
            t->write32(0x8084, 0);
        }
        done = true;
        for (u64 s = fresh; s != 0; s &= s - 1) {
            int irq = 63 - __builtin_clzl(s & -s);
            u64 bit = 1UL << irq;
            irq_handler_list *l = t->m_handlers[irq].m_ptr;
            if (__builtin_expect(t->m_special & bit, 0))
                t->write32(0x80C0, io_irq_table::special_mode(irq));
            if (l == 0) {
                io_irq_outlet *o = t->outlet(irq);
                if (__builtin_expect(o != 0, 1))
                    io_irq_outlet_raise(o);
                continue;
            }
            bool unmask = false;
            l->call(&unmask);
            if (unmask) {
                spin_lock::lock g(&t->m_lock);
                t->clear_masked(irq, bit);
                done = false;
            }
        }
    } while (!done);
}

void io_irq_table::on_eoi(io_irq_outlet *o, int irq)
{
    {
        spin_lock::lock g(&m_lock);
        clear_masked(irq, 1UL << irq);
    }
    io_irq_dispatch(0, 0, this);
}

long io_irq_table::route(int irq, int thread)
{
    irq_handler_list *l = m_handlers[irq].m_ptr;
    if (l == 0)
        return 5;
    u64 bit;
    {
        spin_lock::late_lock g(&m_lock);
        route_source(irq, ((ppe_thread *)sub_2BF304((unsigned int)thread))->m_unit->m_node, thread);
        bit = 1UL << irq;
        if (((pending() | m_masked) & bit) == 0) {
            unmask_source(irq);
            return 0;
        }
    }
    bool unmask = false;
    l->call(&unmask);
    if (!unmask)
        return 0;
    {
        spin_lock::lock g(&m_lock);
        clear_masked(irq, bit);
    }
    io_irq_dispatch(0, 0, this);
    return 0;
}
