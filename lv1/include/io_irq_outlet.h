#ifndef LV1_IO_IRQ_OUTLET_H
#define LV1_IO_IRQ_OUTLET_H

#define OUTLET_PLUG_DISABLED    0x96095A01UL
#define OUTLET_LINE_BUSY        0x96095A02UL
#define OUTLET_INVALID          0x96095A03UL
#define OUTLET_NOT_CONNECTED    0x96095A04UL
#define OUTLET_NOT_RAISED       0x96095A05UL

void ppe_irq_set(irq_plug_target *t, int line);
void ppe_irq_clear(irq_plug_target *t, int line);

struct irq_plug_ctl {
#ifdef IO_IRQ_OUTLET_UNIT
    spin_lock *m_lock;
#else
    spin_lock m_lock;
#endif
};

#ifdef IO_IRQ_OUTLET_UNIT
class plug_lock : public spin_lock::lock {
public:
    plug_lock(spin_lock *l)
    {
        m_held = true;
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        __asm__("" : : "m"(*this));
        m_msr = msr;
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
        m_lock = l;
    }
};
#endif

class outlet_plug : public irq_plug {
public:
    io_irq_outlet *m_outlets[256];
    struct holder {
        auto_release_object *m_ptr;
#ifndef IO_IRQ_OUTLET_UNIT
        holder() : m_ptr(0) { }
#endif
        ~holder()
        {
            if (m_ptr != 0)
                m_ptr->release();
        }
    } m_holders[256];
    bool m_enabled;

    outlet_plug(irq_plug_target *t);
    ~outlet_plug();

    irq_plug_ctl *ctl() { return *(irq_plug_ctl **)this; }
#ifdef IO_IRQ_OUTLET_UNIT
    spin_lock *ctl_lock() { return ctl()->m_lock; }
#endif
    long eoi(int line);
    long disconnect(int line);
    long shutdown();

    void unplug(io_irq_outlet *o, int line)
    {
#ifdef IO_IRQ_OUTLET_UNIT
        plug_lock g(ctl_lock());
        ppe_irq_clear(m_target, line);
        holder &hd = m_holders[line];
        auto_release_object *h = hd.m_ptr;
        m_outlets[line] = 0;
        hd.m_ptr = 0;
#else
        spin_lock::lock g(&ctl()->m_lock);
        ppe_irq_clear(m_target, line);
        auto_release_object *h = m_holders[line].m_ptr;
        m_outlets[line] = 0;
        m_holders[line].m_ptr = 0;
#endif
        if (h != 0)
            h->release();
        o->m_plug = 0;
    }
};

long io_irq_outlet_connect(io_irq_outlet *o, outlet_plug *p, int line,
                           auto_release_object *h);

#endif
