#ifndef LV1_IO_IRQ_H
#define LV1_IO_IRQ_H

#include "ref.h"
#include "spin_lock.h"
#include "cellos_std.h"

class lpar;

typedef unsigned long u64;
typedef unsigned int u32;

class lf_node : public auto_release_object {
public:
    u64 m_next;
};

template <class I> class callback_node;

class lf_list {
public:
    u64 m_head;

    lf_list() : m_head(0) { }
    ~lf_list() { clear(); }

    static void mark(u64 *p)
    {
        u64 old, t;
        __asm__ volatile("1: ldarx %0,0,%2\n\tor %1,%0,%3\n\tstdcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(t) : "r"(p), "r"(1UL) : "cr0", "memory");
    }
    static u64 compare_and_swap(u64 *p, u64 expected, u64 v)
    {
        u64 old;
        __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                         : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
        return old;
    }
    void push(lf_node *n)
    {
        u64 old;
        __asm__ volatile("1: ldarx %0,0,%1\n\tstd %0,0(%2)\n\tlwsync\n\tstdcx. %3,0,%1\n\tbne- 1b"
                         : "=&r"(old) : "r"(&m_head), "b"(&n->m_next), "r"(n) : "cr0", "memory");
        n->add_ref();
    }
    template <class I> void remove(callback_node<I> *n)
    {
        remove(static_cast<lf_node *>(static_cast<auto_release_object *>(n)));
    }
    void remove(lf_node *target)
    {
        u64 *prev = &m_head;
        mark(&target->m_next);
        u64 cur = *prev;
        while (__builtin_expect(cur != 0, 1)) {
            lf_node *n = (lf_node *)(cur & ~1UL);
            u64 next = n->m_next;
            bool marked = next & 1;
            if (__builtin_expect(marked, 0)) {
                next &= ~1UL;
                if (__builtin_expect(compare_and_swap(prev, cur, next) != cur, 0)) {
                    prev = &m_head;
                    cur = *prev;
                    continue;
                }
                n->release();
                if (__builtin_expect(n == target, 1))
                    return;
                cur = next;
                continue;
            }
            prev = &n->m_next;
            cur = next;
        }
    }
    void clear()
    {
        u64 cur;
        while (__builtin_expect((cur = m_head) != 0, 0))
            remove((lf_node *)(cur & ~1UL));
    }
};

template <class I> class callback_node : public auto_release_object {
public:
    u64 m_next;
    template <class C, class A1> callback_node(lf_list *l, C *, A1 a1)
    {
        m_next = 0;
        new (this + 1) C(a1);
        l->push(lf_of(this));
    }
#ifdef RSX_IRQ_GLUE_UNIT
    template <class C, class A1, class A2> callback_node(lf_list *l, C *, const A1 &a1, A2 a2)
#else
    template <class C, class A1, class A2> callback_node(lf_list *l, C *, A1 a1, A2 a2)
#endif
    {
        m_next = 0;
        new (this + 1) C(a1, a2);
        l->push(lf_of(this));
    }
    template <class C, class A1, class A2, class A3>
    callback_node(lf_list *l, C *, A1 a1, A2 a2, A3 a3)
    {
        m_next = 0;
        new (this + 1) C(a1, a2, a3);
        l->push(lf_of(this));
    }
    virtual ~callback_node();
    I *callback() { return (I *)(this + 1); }

    static void *operator new(unsigned long n, unsigned long extra) throw()
    {
        return std::malloc(n + extra);
    }
};

template <class I> inline lf_node *lf_of(callback_node<I> *n)
{
    return static_cast<lf_node *>(static_cast<auto_release_object *>(n));
}

class irq_callback {
public:
    virtual ~irq_callback() { }
    virtual void invoke(void *source, bool *unmask) = 0;
};
typedef callback_node<irq_callback> irq_callback_node;

class partition_callback {
public:
    virtual ~partition_callback() { }
    virtual void invoke(lpar *p, int event) = 0;
};
typedef callback_node<partition_callback> partition_callback_node;

class partition_function : public partition_callback {
public:
    void (*m_fn)(lpar *p, int event);

    partition_function(void (*fn)(lpar *, int)) : m_fn(fn) { }
    void invoke(lpar *p, int event) { m_fn(p, event); }
};

extern lf_list g_partition_callbacks;

class irq_handler_list : public auto_release_object {
public:
    lf_list m_lists[1];

    irq_handler_list();
    virtual ~irq_handler_list();

    void call(bool *unmask)
    {
        lf_list *l = &m_lists[0];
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
            n->callback()->invoke(this, unmask);
            cur = next;
        }
    }
};

struct be_node {
    char pad0[16];
    u32 m_id;
};
struct be_unit {
    char pad0[8];
    be_node *m_node;
};
struct ppe_thread {
    be_unit *m_unit;
    int pad8;
    int m_thread;
};
struct irq_plug_target {
    char pad0[1576];
    ppe_thread *m_thread;
};
struct irq_plug {
    char pad0[8];
    irq_plug_target *m_target;
};

#include "lpar.h"

extern char g_io_irq_outlet_class[];
extern char g_io_irq_owner[];

class io_irq_outlet : public lpar_object {
public:
    spin_lock m_lock;
#ifdef IO_IRQ_OUTLET_UNIT
    lf_list m_lists[3];
    lf_list *on_connect() { return &m_lists[0]; }
    lf_list *on_eoi() { return &m_lists[1]; }
    lf_list *on_destroy() { return &m_lists[2]; }
#else
    lf_list m_on_connect;
    lf_list m_on_eoi;
    lf_list m_on_destroy;
#endif
    lpar *m_lpar;
    irq_plug *m_plug;
    char *m_owner;
    int m_irq;
    bool m_valid;
    bool m_raised;

    io_irq_outlet(u64 *status, lpar *l, char *owner);
#ifdef IO_IRQ_OUTLET_DTOR
    virtual ~io_irq_outlet();
#endif
};
long io_irq_outlet_raise(io_irq_outlet *o);
long io_irq_outlet_destroy(io_irq_outlet *o);

struct outlet_ref : weak_ref {
    outlet_ref() { owner = 0; }

    void set(auto_release_object *o)
    {
        if (__builtin_expect(owner != 0, 1))
            owner->detach(this);
        if (__builtin_expect(o != 0, 1))
            o->attach(this);
    }
};
struct handler_ref {
    irq_handler_list *m_ptr;
    handler_ref() : m_ptr(0) { }
};

class io_irq_table {
public:
    spin_lock m_lock;
    char *m_regs;
    u64 m_masked;
    outlet_ref m_outlets[64];
    handler_ref m_handlers[64];
    u32 m_config[64];
    unsigned char m_priority[64];
    irq_callback_node *m_on_connect[64];
    irq_callback_node *m_on_eoi[64];
    u64 m_reserved[64];
    u64 m_unused;
    u64 m_special;

    io_irq_table(u64 *status, char *regs);
    void init_hardware();
    void stop();
    void on_connect(io_irq_outlet *o, int irq);
    long disconnect(int irq);
    long connect(int irq, io_irq_outlet *o);
    void on_eoi(io_irq_outlet *o, int irq);
    long route(int irq, int thread);

    u32 read32(u32 offset) { return *(volatile u32 *)(m_regs + offset); }
    void write32(u32 offset, u32 v) { *(volatile u32 *)(m_regs + offset) = v; }

    u64 pending()
    {
        u64 lo = read32(0x8104);
        return (u64)read32(0x8100) << 32 | lo;
    }

    void write_config(int irq, u32 v)
    {
        m_config[irq] = v;
        write32(0x8200 + irq * sizeof(u64), v);
    }
    void mask_source(int irq) { write_config(irq, m_config[irq] & ~0x70000); }
    void unmask_source(int irq)
    {
        write_config(irq, (m_config[irq] & ~0x70000) | m_priority[irq] << 16);
    }
    void route_source(int irq, be_node *n, int thread)
    {
        write_config(irq, (14 + (long)(thread != 0)) | ((m_config[irq] & ~0xFF) | n->m_id << 4));
    }
    void clear_masked(int irq, u64 bit)
    {
        u64 masked = m_masked;
        u64 now = masked & ~bit;
        m_masked = now;
        if (masked != now)
            unmask_source(irq);
    }

    io_irq_outlet *outlet(int irq)
    {
        auto_release_object *o = m_outlets[irq].owner;
        if (__builtin_expect(o != 0, 1) && __builtin_expect(o->m_count >> 2 != 0, 1))
            return (io_irq_outlet *)o;
        return 0;
    }

#ifdef IO_IRQ_ADD_HANDLER
    template <class T> long add_handler(int irq, T *obj, void (T::*fn)(void *, bool *));
#endif

    static u32 special_mode(int irq)
    {
        switch (irq) {
        case 47: return 271;
        case 49: return 257;
        case 50: return 258;
        default: return 256;
        }
    }
};

extern io_irq_table *g_io_irq_table;

#ifdef IO_IRQ_ADD_HANDLER
template <class T> class irq_method : public irq_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *source, bool *unmask);

    irq_method(T *obj, void (T::*fn)(void *, bool *)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *source, bool *unmask) { (m_obj->*m_fn)(source, unmask); }
};

template <class T>
long io_irq_table::add_handler(int irq, T *obj, void (T::*fn)(void *, bool *))
{
    spin_lock::lock g(&m_lock);
    if (outlet(irq) != 0 || m_handlers[irq].m_ptr != 0)
        return 0xFE8FFD01;
    irq_handler_list *l = new (std::nothrow) irq_handler_list;
    if (l == 0)
        return 1;
    irq_callback_node *n = new (sizeof(irq_method<T>))
        irq_callback_node(&l->m_lists[0], (irq_method<T> *)0, obj, fn);
    m_reserved[irq] = (u64)n;
    l->add_ref();
    irq_handler_list *old = m_handlers[irq].m_ptr;
    m_handlers[irq].m_ptr = l;
    if (old != 0)
        old->release();
    return 0;
}
#endif

void io_irq_dispatch(void *, void *, io_irq_table *t);

#include "event_port.h"

#endif
