#define IO_IRQ_OUTLET_DTOR
#define IO_IRQ_OUTLET_UNIT
#define SPIN_LOCK_LATE_LOCK
#include "io_irq.h"
#include "ppe_context.h"
#include "lpar.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "unit_counter.h"
#include "io_irq_outlet.h"

static inline outlet_plug *plug_of(io_irq_outlet *o)
{
    return (outlet_plug *)o->m_plug;
}

class outlet_event {
public:
    virtual ~outlet_event();
    virtual void invoke(void *source) = 0;
};

static inline void call_all(lf_list *l, io_irq_outlet *o)
{
    u64 *prev = &l->m_head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        irq_callback_node *n = (irq_callback_node *)(cur & ~1UL);
        u64 next = n->m_next;
        bool marked = next & 1;
        if (__builtin_expect(marked, 0)) {
            next &= ~1UL;
            if (__builtin_expect(lf_list::compare_and_swap(prev, cur, next) != cur, 0)) {
                prev = &l->m_head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        ((outlet_event *)n->callback())->invoke(o);
        cur = next;
    }
}

io_irq_outlet::io_irq_outlet(u64 *status, lpar *l, char *owner)
    : lpar_object(status, g_io_irq_outlet_class, l, 0), m_owner(owner)
{
    m_lpar = l;
    m_plug = 0;
    m_irq = 0;
    m_valid = false;
    m_raised = false;
    if (__builtin_expect(*status == 0, 1))
        m_valid = true;
}

outlet_plug::outlet_plug(irq_plug_target *t)
{
    u64 a, b;
    ADDR_PAIR(a, b, sym_600070, sym_600070);
    char *base = *(char **)(*(char **)(*(char **)((char *)t + 0x5d8) + 64) + 40);
    *(char **)this = base + a - b;
    m_target = t;
    memset_stub(m_outlets, 0, sizeof m_outlets);
    for (holder *h = m_holders; h != m_holders + 256; h++)
        h->m_ptr = 0;
    m_enabled = true;
    memset_stub(m_outlets, 0, sizeof m_outlets);
}

long io_irq_outlet_raise(io_irq_outlet *o)
{
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(!o->m_valid, 0))
        return OUTLET_INVALID;
    if (__builtin_expect(!o->m_raised, 1)) {
        o->m_raised = true;
        outlet_plug *p = plug_of(o);
        if (__builtin_expect(p != 0, 1)) {
            spin_lock::lock pg(p->ctl_lock());
            ppe_irq_set(p->m_target, o->m_irq);
        }
    }
    return 0;
}

long io_irq_outlet_connect(io_irq_outlet *o, outlet_plug *p, int line, auto_release_object *h)
{
    {
        spin_lock::lock g(&o->m_lock);
        spin_lock::lock pg(p->ctl_lock());
        if (__builtin_expect(!o->m_valid, 0))
            return OUTLET_INVALID;
        if (__builtin_expect(o->m_plug != 0, 0))
            return OUTLET_NOT_CONNECTED;
        o->m_plug = p;
        o->m_irq = line;
        long rc = OUTLET_PLUG_DISABLED;
        if (__builtin_expect(!p->m_enabled, 0)
            || (rc = OUTLET_LINE_BUSY, __builtin_expect(p->m_outlets[line] != 0, 0))) {
            o->m_plug = 0;
            return rc;
        }
        p->m_outlets[line] = o;
        if (h != 0)
            h->add_ref();
        auto_release_object *old = p->m_holders[line].m_ptr;
        p->m_holders[line].m_ptr = h;
        if (old != 0)
            old->release();
        if (o->m_raised)
            ppe_irq_set(plug_of(o)->m_target, line);
        else
            ppe_irq_clear(plug_of(o)->m_target, line);
    }
    call_all(o->on_connect(), o);
    return 0;
}

long io_irq_outlet_eoi(io_irq_outlet *o)
{
    {
        spin_lock::lock g(&o->m_lock);
        if (__builtin_expect(!o->m_valid, 0))
            return OUTLET_INVALID;
        if (__builtin_expect(!o->m_raised, 0))
            return OUTLET_NOT_RAISED;
        outlet_plug *p = plug_of(o);
        if (__builtin_expect(p == 0, 0))
            return OUTLET_NOT_CONNECTED;
        o->m_raised = false;
        spin_lock::lock pg(p->ctl_lock());
        ppe_irq_clear(p->m_target, o->m_irq);
    }
    call_all(o->on_eoi(), o);
    return 0;
}

long outlet_plug::eoi(int line)
{
    io_irq_outlet *o = m_outlets[line];
    if (__builtin_expect(o == 0, 0))
        return OUTLET_NOT_CONNECTED;
    return io_irq_outlet_eoi(o);
}

long io_irq_outlet_destroy(io_irq_outlet *o)
{
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(!o->m_valid, 0))
        return OUTLET_INVALID;
    call_all(o->on_destroy(), o);
    outlet_plug *p = plug_of(o);
    int line = o->m_irq;
    switch ((long)p) {
    case 0:
        break;
    default:
        p->unplug(o, line);
    }
    o->m_valid = false;
    void **slot = &o->m_lpar->m_objects.at(o->m_entry.m_id);
    auto_release_object *old = (auto_release_object *)swap_pointer(slot, (void *)0);
    if (old != 0)
        old->release();
    return 0;
}

long io_irq_outlet_disconnect(io_irq_outlet *o)
{
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(!o->m_valid, 0))
        return OUTLET_INVALID;
    outlet_plug *p = plug_of(o);
    int has = __builtin_expect(p != 0, 1);
    if (!has)
        return OUTLET_NOT_CONNECTED;
    p->unplug(o, o->m_irq);
    spin_lock::lock pg(p->ctl_lock());
    return p->m_enabled ? 0 : OUTLET_PLUG_DISABLED;
}

io_irq_outlet::~io_irq_outlet()
{
    io_irq_outlet_disconnect(this);
}

long outlet_plug::disconnect(int line)
{
    io_irq_outlet *o = m_outlets[line];
    if (__builtin_expect(o == 0, 0))
        return OUTLET_NOT_CONNECTED;
    return io_irq_outlet_disconnect(o);
}

long outlet_plug::shutdown()
{
    spin_lock::lock g(ctl_lock());
    if (!m_enabled)
        return OUTLET_PLUG_DISABLED;
    g.release();
    for (long i = 0; i != 256; i++) {
        io_irq_outlet *o = m_outlets[i];
        if (o != 0) {
            spin_lock::lock og(&o->m_lock);
            outlet_plug *p = plug_of(o);
            if (p == this) {
                int line = o->m_irq;
                if (p != 0)
                    p->unplug(o, line);
            }
        }
    }
    m_enabled = false;
    return 0;
}

outlet_plug::~outlet_plug()
{
    shutdown();
}

void *ppe_irq_controller(char *o)
{
    return *(void **)(*(char **)(o + 120) + 64);
}

static second_unit s_second_unit;
