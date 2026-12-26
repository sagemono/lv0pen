#include "event_port.h"
#include "outlet_listener.h"
#include "cellos_std.h"

template <class T> class held_ref {
public:
    T *m_ptr;

    held_ref(T *p) : m_ptr(0)
    {
        if (p != 0)
            p->add_ref();
        m_ptr = p;
    }
    held_ref(const held_ref &r) : m_ptr(0)
    {
        T *p = r.m_ptr;
        if (p != 0)
            p->add_ref();
        m_ptr = p;
    }
    ~held_ref()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
    T *get() const { return m_ptr; }
};

template <class T> class kept_ref {
public:
    T *m_ptr;

    kept_ref(T *p) : m_ptr(p)
    {
        if (p != 0)
            p->add_ref();
    }
    ~kept_ref() { m_ptr->release(); }
    T *get() const { return m_ptr; }
};

class listener_method : public irq_callback {
public:
    held_ref<auto_release_object> m_obj;
    void (outlet_listener::*m_fn)(void *, bool *);

    listener_method(held_ref<auto_release_object> &obj, void (outlet_listener::*fn)(void *, bool *))
        : m_obj(obj.get()), m_fn(fn) { }
    ~listener_method() { }
    void invoke(void *source, bool *unmask);
};

outlet_listener::outlet_listener()
{
    m_outlet.owner = 0;
    m_node = 0;
}

outlet_listener::~outlet_listener()
{
    outlet_ref *r = &m_outlet;
    io_irq_outlet *o = (io_irq_outlet *)r->owner;
    int has = __builtin_expect(o != 0, 1);
    if (has && __builtin_expect(o->m_count >> 2 != 0, 1))
        o->m_on_eoi.remove(m_node);
    if (r->owner != 0)
        r->owner->detach(r);
}

void lpar_object::started()
{
}

void lpar_object::stopped()
{
}

template class partition_method<lpar_object>;

void listener_method::invoke(void *source, bool *unmask)
{
    ((outlet_listener *)m_obj.get()->*m_fn)(source, unmask);
}

lf_node *make_listener_node(lf_list *list, held_ref<auto_release_object> obj,
                            void (outlet_listener::*fn)(void *, bool *))
{
    return lf_of(new (sizeof(listener_method))
        irq_callback_node(list, (listener_method *)0, obj, fn));
}

void outlet_listener::attach_outlet(io_irq_outlet *o)
{
    outlet_ref *r = &m_outlet;
    if (__builtin_expect(r->owner != 0, 1))
        r->owner->detach(r);
    if (__builtin_expect(o != 0, 1))
        o->attach(r);
    kept_ref<auto_release_object> self(this);
    lf_node *n = make_listener_node(&o->m_on_eoi, self.get(), &outlet_listener::on_eoi);
    m_node = n;
}

void lpar_object::on_partition(lpar *p, int event)
{
    if (event == 0) {
        started();
        return;
    }
    if (event == 3) {
        p->m_callbacks.remove(m_node);
        m_node = 0;
        stopped();
    }
}

void partition_object_publish(lpar_object *o)
{
    void *&slot = o->m_owner->m_objects.at(o->m_entry.m_id);
    if (o != 0)
        o->add_ref();
    auto_release_object *old = swap_pointer((auto_release_object **)&slot, (auto_release_object *)o);
    if (old != 0)
        old->release();
}

void partition_object_unpublish(lpar_object *o)
{
    void *&slot = o->m_owner->m_objects.at(o->m_entry.m_id);
    auto_release_object *old = swap_pointer((auto_release_object **)&slot, (auto_release_object *)0);
    if (old != 0)
        old->release();
}
