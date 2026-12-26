#define IO_IRQ_OUTLET_DTOR
#define PPE_CONTEXT_OF_TLS
#define PPE_CONTEXT_OF_VOLATILE
#include "io_irq.h"
#include "ppe_context.h"
#include "lpar.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "unit_counter.h"
#include "io_irq_outlet.h"

extern char g_logical_ppe_class[];
class logical_ppe;
typedef void (*ppe_init_hook)(u64 *status, logical_ppe *p);
typedef void (*ppe_hook)(logical_ppe *p);
extern ppe_init_hook const g_ppe_ctors[], g_ppe_ctors_end[];
extern ppe_hook const g_ppe_dtors[], g_ppe_dtors_end[];

class ppe_callback {
public:
    virtual ~ppe_callback() { }
    virtual void invoke(logical_ppe *p, int event) = 0;
};
typedef callback_node<ppe_callback> ppe_callback_node;

lf_list g_ppe_callbacks;

static logical_ppe_unit s_logical_ppe_unit;
static iosys_unit s_iosys_unit;

template <class T> class member_context_callback : public context_callback {
public:
    T *m_obj;
    void (T::*m_fn)();

    member_context_callback(T *obj, void (T::*fn)()) : m_obj(obj), m_fn(fn) { }
    void invoke() { (m_obj->*m_fn)(); }
};

class ppe_object : public lpar_object {
public:
    ppe_object(u64 *status, char *cls, lpar *owner, u64 id)
        : lpar_object(status, cls, owner, id) { }
    lpar *owner() { return m_owner.get(); }
};

void return_to_guest(u64 srr0, u64 srr1);

class logical_ppe : public ppe_object, public address_space_base {
public:
    lf_list m_on_event;
    lpar_ppe *m_threads;
    u64 m_r128;
    context_callback_node *m_node;
    outlet_plug *m_plugs[2];
    u64 m_restart;
    u64 m_srr0;
    u64 m_srr1;
    u32 m_running;
    int m_state;
    bool m_r192;

    logical_ppe(u64 *status, lpar *p, partition_ppe *cpus, u64 rmo, u64 rmo_size,
                heap **heaps, stockpile **pools, auto_release_object ***releases);
    ~logical_ppe();
    void started();
    void stopped();

    long eoi(unsigned int thread, int line);
    long disconnect(unsigned int thread, int line);
    long connect(unsigned int thread, int line, io_irq_outlet *o, auto_release_object *h);
    long set_pending_buffer(unsigned int thread, u64 *buf);
    void thread_stopped();
    void run();

    spin_lock *lock() { return (spin_lock *)&m_rw_lock; }
    ppe_context *context(unsigned int i) { return ppe_context::of(m_threads->m_tp[i]); }

    void notify(lf_list *l, int event)
    {
        u64 *prev = &l->m_head;
        u64 cur = *prev;
        while (cur != 0) {
            ppe_callback_node *n = (ppe_callback_node *)(cur & ~1UL);
            u64 next = n->m_next;
            if (next & 1) {
                next &= ~1UL;
                if (lf_list::compare_and_swap(prev, cur, next) != cur) {
                    prev = &l->m_head;
                    cur = *prev;
                    continue;
                }
                n->release();
                cur = next;
                continue;
            }
            prev = &n->m_next;
            n->callback()->invoke(this, event);
            cur = next;
        }
    }
    void notify_all(int event)
    {
        notify(&m_on_event, event);
        notify(&g_ppe_callbacks, event);
    }
};

long logical_ppe::eoi(unsigned int thread, int line)
{
    return m_plugs[thread]->eoi(line);
}

long logical_ppe::disconnect(unsigned int thread, int line)
{
    return m_plugs[thread]->disconnect(line);
}

long logical_ppe::connect(unsigned int thread, int line, io_irq_outlet *o, auto_release_object *h)
{
    return io_irq_outlet_connect(o, m_plugs[thread], line, h);
}

long logical_ppe::set_pending_buffer(unsigned int thread, u64 *buf)
{
    spin_lock::lock g(lock());
    if (m_state == 3)
        return 7;
    if (m_r192)
        return 5;
    spin_lock::lock pg(&m_threads->m_partition->m_lock);
    context(thread)->set_pending_buffer(buf);
    return 0;
}

void logical_ppe::stopped()
{
    if (__builtin_expect(m_threads == 0, 0))
        return;
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i != n; i++)
        m_threads->context(i)->wake();
}

void logical_ppe::started()
{
    if (__builtin_expect(m_threads == 0, 0))
        return;
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i != n; i++)
        m_threads->context(i)->wake();
}

static void logical_ppe_entry(logical_ppe *p);

logical_ppe::logical_ppe(u64 *status, lpar *p, partition_ppe *cpus, u64 rmo, u64 rmo_size,
                         heap **heaps, stockpile **pools, auto_release_object ***releases)
    : ppe_object(status, g_logical_ppe_class, p, 0),
      m_threads(0), m_r128(0), m_node(0), m_restart(0), m_srr0(256),
      m_srr1(0x8000000000000000UL)
{
    m_plugs[0] = 0;
    m_plugs[1] = 0;
    m_running = sub_2BF2FC();
    m_state = 0;
    m_r192 = false;
    if (*status == 0) {
        m_threads = create_lpar_ppe(cpus, rmo, rmo_size, (u64)logical_ppe_entry, (u64)this,
                                    heaps, pools, releases);
        if (m_threads == 0) {
            *status = 1;
        } else {
            m_node = new (sizeof(member_context_callback<logical_ppe>))
                context_callback_node(&m_threads->m_list, (member_context_callback<logical_ppe> *)0,
                                      this, &logical_ppe::thread_stopped);
            if (m_node == 0) {
                *status = 1;
            } else {
                int n = sub_2BF2FC();
                for (int i = 0; i != n; i++) {
                    ppe_context *c = context(i);
                    c->m_flags[4] = 1;
                    outlet_plug *plug = new (std::nothrow) outlet_plug((irq_plug_target *)c);
                    m_plugs[i] = plug;
                    if (plug == 0 && *status == 0)
                        *status = 1;
                }
            }
        }
    }
    u64 a, b;
    ADDR_PAIR(a, b, sym_600070, sym_600000);
    void *data = std::malloc(a - b);
    if (data != 0) {
        m_data = data;
        for (ppe_init_hook const *h = g_ppe_ctors; h != g_ppe_ctors_end; h++)
            (*h)(status, this);
    } else {
        *status = 1;
    }
    if (*status == 0) {
        m_state = 1;
        notify(&g_ppe_callbacks, 0);
    }
}

logical_ppe::~logical_ppe()
{
    if (m_state != 0)
        notify_all(1);
    void *data = m_data;
    if (data != 0) {
        for (ppe_hook const *h = g_ppe_dtors; h != g_ppe_dtors_end; h++)
            (*h)(this);
        m_data = 0;
        std::free(data);
    }
    if (m_threads != 0) {
        if (m_node != 0)
            m_threads->m_list.remove(m_node);
        int n = sub_2BF2FC();
        for (int i = 0; i != n; i++)
            delete m_plugs[i];
        delete m_threads;
    }
}

void logical_ppe::thread_stopped()
{
    if (m_restart == 0)
        notify_all(4);
    if (__sync_fetch_and_sub(&m_running, 1) == 1) {
        m_state = 2;
        ((lpar *)owner())->release_user();
        notify_all(5);
    }
}

extern __thread lpar *t_partition;
extern __thread logical_ppe *t_ppe;

void logical_ppe::run()
{
    t_partition = owner();
    t_ppe = this;
    if (m_restart != 0) {
        notify_all(2);
    } else {
        notify_all(3);
        return_to_guest(m_srr0, m_srr1);
    }
}

static void logical_ppe_entry(logical_ppe *p)
{
    p->run();
}

class time_variable : public auto_release_object {
public:
    struct slot { u64 time; int flags; } *m_slots;
    int m_count;
    int m_flags_count;

    time_variable(u64 *status, int n, int m);
    ~time_variable();
};

time_variable::~time_variable()
{
    if (m_slots != 0)
        std::free(m_slots);
}

time_variable::time_variable(u64 *status, int n, int m)
    : m_slots(0), m_count(n), m_flags_count(m)
{
    if (*status != 0)
        return;
    m_slots = (slot *)std::malloc(n * sizeof(slot));
    if (m_slots == 0)
        *status = 1;
    else
        memset_stub(m_slots, 0, n * sizeof(slot));
}

extern char g_event_port_owner[];

class event_receive_port;
class port_callback {
public:
    virtual ~port_callback() { }
    virtual void invoke(event_receive_port *p) = 0;
};
typedef callback_node<port_callback> port_callback_node;

class event_receive_port : public io_irq_outlet {
public:
    struct handlers {
        u64 m_head;

        handlers() : m_head(0) { }
        ~handlers()
        {
            lf_node *n = (lf_node *)(m_head & ~1UL);
            while (n != 0) {
                n->release();
                n = (lf_node *)(n->m_next & ~1UL);
            }
        }
    } m_handlers;
    u64 m_rA0;

    event_receive_port(u64 *status, lpar *p) : io_irq_outlet(status, p, g_event_port_owner) { }
};

static inline event_receive_port *find_port(u64 id)
{
    lpar_object *o = find_object(id);
    if (o == 0 || o->m_class != g_io_irq_outlet_class
        || ((io_irq_outlet *)o)->m_owner != g_event_port_owner)
        return 0;
    return (event_receive_port *)o;
}

static inline bool port_valid(event_receive_port *p)
{
    spin_lock::lock g(&p->m_lock);
    return p->m_valid;
}

long destruct_event_receive_port(u64 id)
{
    event_receive_port *p = find_port(id);
    if (p == 0 || !port_valid(p))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    long r = io_irq_outlet_destroy(p);
    if (r != 0) {
        if (r == OUTLET_INVALID)
            return LV1_STATUS(1, LV1_NO_ENTRY);
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
    u64 *prev = &p->m_handlers.m_head;
    u64 cur = *prev;
    while (cur != 0) {
        port_callback_node *n = (port_callback_node *)(cur & ~1UL);
        u64 next = n->m_next;
        if (next & 1) {
            next &= ~1UL;
            if (lf_list::compare_and_swap(prev, cur, next) != cur) {
                prev = &p->m_handlers.m_head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        n->callback()->invoke(p);
        cur = next;
    }
    return 0;
}

long construct_event_receive_port(u64 *out)
{
    u64 status = 0;
    lpar *l = t_partition;
    event_receive_port *p = new (std::nothrow) event_receive_port(&status, l);
    if (p == 0 || status != 0)
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    void **slot = &l->m_objects.at(p->m_entry.m_id);
    p->add_ref();
    auto_release_object *old = (auto_release_object *)swap_pointer(slot, (void *)p);
    if (old != 0)
        old->release();
    *out = p->m_entry.m_id;
    return 0;
}

long send_event_locally(u64 id)
{
    event_receive_port *p = find_port(id);
    if (__builtin_expect(p == 0, 0) || !port_valid(p))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    long r = io_irq_outlet_raise(p);
    if (r != 0) {
        if (r == OUTLET_INVALID)
            return LV1_STATUS(1, LV1_NO_ENTRY);
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
    return 0;
}
