#include "rw_spin_lock.h"
#include "rsx_driver.h"
#include "io_irq.h"
#include "lpar.h"
#include "event_port.h"

#define RSX_FILE "device/eic.cc"

class iic;
iic *cpu_iic(unsigned int cpu);
u32 cpu_count();
long iic_add_handler(iic *c, int kind, void (*fn)(void *, void *, void *),
                     void *arg);

extern char g_rsx_outlet_owner[];

class rsx_eic;

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

template <class T> struct slot_call {
    T *m_obj;
    void (T::*m_fn)(void *source, int slot);
    int m_slot;

    void operator()(void *source) { (m_obj->*m_fn)(source, m_slot); }
};
template <class T> class slot_irq_callback : public irq_callback {
public:
    slot_call<T> m_call;

    slot_irq_callback(T *obj, void (T::*fn)(void *, int), int slot)
    {
        m_call.m_obj = obj;
        m_call.m_fn = fn;
        m_call.m_slot = slot;
    }
    void invoke(void *source, bool *) { m_call(source); }
};

class rsx_eic {
public:
    rw_spin_lock m_lock;
    outlet_ref m_outlets[15];
    irq_callback_node *m_on_connect[15];
    irq_callback_node *m_on_eoi[15];

    void enable(int slot);
    void on_connect(void *source, int slot);
    void on_eoi(void *source, int slot);
    long hook(int slot, io_irq_outlet *o);

    io_irq_outlet *outlet(u64 slot)
    {
        auto_release_object *o = m_outlets[slot].owner;
        if (__builtin_expect(o != 0, 1) && __builtin_expect(o->m_count >> 2 != 0, 1))
            return (io_irq_outlet *)o;
        return 0;
    }
};

rsx_eic *g_rsx_eic;

#define REG(o) (*(volatile u32 *)(g_rsx_regs.base + (o)))

void rsx_lock::hw_acquire()
{
    __asm__ volatile("mr 1,1");
    for (u32 n = 0; n < 1000002; n++)
        if ((rsx_rd32(0x140) & 3) == 1)
            break;
    __asm__ volatile("mr 2,2");
    u32 v = rsx_rd32(0x140);
    rsx_wr32(0x140, v & ~3);
}

void rsx_lock::hw_release()
{
    u32 v = rsx_rd32(0x140);
    rsx_wr32(0x140, (v & ~3) | 1);
}

void rsx_eic::on_connect(void *, int)
{
}

void rsx_lock::init()
{
    rsx_wr32(0x88008, rsx_rd32(0x88008) | 0x100000);
    rsx_wr32(0x88008, rsx_rd32(0x88008) | 1);
    rsx_wr32(0x88008, rsx_rd32(0x88008) | 0x10000);
    rsx_wr32(0x88008, rsx_rd32(0x88008) | 0x1000);
    rsx_wr32(0x88008, rsx_rd32(0x88008) | 0x100);
    rsx_wr32(0x88008, rsx_rd32(0x88008) | 0x10);
    rsx_wr32(0x88004, rsx_rd32(0x88004) | 1);
    rsx_wr32(0x8800C, 0xE000);
}

void rsx_eic_release(rsx_eic *e)
{
    for (int i = 0; i < 15; i++) {
        outlet_ref *r = &e->m_outlets[i];
        if (__builtin_expect(r->owner != 0, 1))
            r->owner->detach(r);
    }
}

void rsx_eic_raise(rsx_eic *e, u64 a, u64 irq)
{
    io_irq_outlet *o = e->outlet(a + irq);
    if (__builtin_expect(o != 0, 1))
        io_irq_outlet_raise(o);
}

void rsx_eic::enable(int slot)
{
    rw_spin_lock::writer_lock g(&m_lock);
    switch (slot) {
    case 0: case 1: case 2: case 3: case 6:
        break;
    case 4:
        rsx_wr32(0x88008, rsx_rd32(0x88008) | 0x10000);
        break;
    case 5:
        rsx_wr32(0x88008, rsx_rd32(0x88008) | 0x10);
        break;
    case 7: case 8: case 9: case 10: case 11: case 12: case 13: case 14:
        rsx_contexts_raise_pending();
        break;
    default:
        RSX_ASSERT(0, 316);
    }
}

void rsx_eic::on_eoi(void *, int slot)
{
    enable(slot);
}

u64 rsx_eic_detach(u64 slot)
{
    rsx_eic *e = g_rsx_eic;
    RSX_ASSERT(e != 0, 421);
    if (__builtin_expect(slot > 14, 0))
        return 0x1FFFFFFFAUL;
    io_irq_outlet *o = e->outlet(slot);
    if (o == 0)
        return 0xFFFFFFF5UL;
    io_irq_outlet_destroy(o);
    return 0;
}

long rsx_eic::hook(int slot, io_irq_outlet *o)
{
    typedef slot_irq_callback<rsx_eic> cb;
    m_on_connect[slot] = new (sizeof(cb)) irq_callback_node(&o->m_on_connect, (cb *)0, this,
                                                            &rsx_eic::on_connect, slot);
    m_on_eoi[slot] = new (sizeof(cb)) irq_callback_node(&o->m_on_eoi, (cb *)0, this,
                                                        &rsx_eic::on_eoi, slot);
    if (outlet(slot) != 0)
        return 0x2F606C91;
    m_outlets[slot].set(o);
    return 0;
}

u64 rsx_eic_attach(u64 slot, u64 *id)
{
    lpar *p = t_partition;
    RSX_ASSERT(p != 0, 383);
    rsx_eic *e = g_rsx_eic;
    RSX_ASSERT(e != 0, 386);
    if (__builtin_expect(slot > 14, 0))
        return 0x1FFFFFFFAUL;
    io_irq_outlet *o = e->outlet(slot);
    if (o) {
        *id = o->m_entry.m_id;
        return 0;
    }
    u64 status = 0;
    o = new (std::nothrow) io_irq_outlet(&status, p, g_rsx_outlet_owner);
    if (o == 0 || status != 0)
        return 0xFFFFFFFEUL;
    if (e->hook(slot, o) != 0)
        return 0x1FFFFFFF7UL;
    lpar_object **at = (lpar_object **)&p->m_objects.at(o->m_entry.m_id);
    o->add_ref();
    lpar_object *old = swap_pointer(at, (lpar_object *)o);
    if (old != 0)
        old->release();
    *id = o->m_entry.m_id;
    return 0;
}

static void rsx_eic_handler(void *, void *, void *arg);

void rsx_eic_create()
{
    rsx_eic *e = new (std::nothrow) rsx_eic;
    if (e == 0)
        abend("RSX EIC driver initialization failed");
    memset_stub(e->m_on_connect, 0, sizeof(e->m_on_connect));
    memset_stub(e->m_outlets, 0, sizeof(e->m_outlets));
    g_rsx_eic = e;
    u32 n = cpu_count();
    for (u32 i = 0; i != n; i++)
        iic_add_handler(cpu_iic(i), 0, rsx_eic_handler, e);
}

static inline rsx_timer *rsx_handler_timer()
{
    rsx_device *d = rsx_device_get(g_rsx_device_id);
    return d ? &d->m_timer : 0;
}
#define TIMED(i, body)                                                  \
    do {                                                                \
        rsx_timer *t = rsx_handler_timer();                             \
        if (t)                                                          \
            t->starts[(i) - 1] = rsx_time_base();                       \
        body;                                                           \
        t = rsx_handler_timer();                                        \
        if (t)                                                          \
            t->counts[(i) - 1]++;                                       \
        t = rsx_handler_timer();                                        \
        if (t)                                                          \
            t->totals[(i) - 1] += rsx_time_base() - t->starts[(i) - 1]; \
    } while (0)

static inline volatile u32 *crtc_reg(u32 crtc, u64 off)
{
    return (volatile u32 *)(g_rsx_regs.base + (u32)(crtc << 13) + off);
}

static inline u32 crtc_rd(u32 crtc, u64 off)
{
    __asm__ volatile("eieio");
    return *crtc_reg(crtc, off);
}

static inline void crtc_wr(u32 crtc, u64 off, u32 v)
{
    __asm__ volatile("eieio");
    *crtc_reg(crtc, off) = v;
}

static inline void crtc_ack(u32 crtc)
{
    crtc_wr(crtc, 0x600140, crtc_rd(crtc, 0x600140) & ~1);
    crtc_wr(crtc, 0x600100, crtc_rd(crtc, 0x600100) | 1);
}

void rsx_eic_handle_engines()
{
    rsx_wr32(0x140, rsx_rd32(0x140) & ~3);
    u32 pending = rsx_rd32(0x100);
    bool again = true;
    if (pending & 0x100) {
        TIMED(4, {
            RSX_ASSERT(rsx_get_device()->m_fifo != 0, 226);
            again = rsx_get_device()->m_fifo->handle_interrupt() & 1;
        });
    }
    if (pending & 0x1000) {
        TIMED(5, {
            RSX_ASSERT(rsx_get_device()->m_graph != 0, 236);
            rsx_get_device()->m_graph->handle_interrupt();
        });
    }
    if (pending & 0x1000000)
        crtc_ack(0);
    if (pending & 0x2000000)
        crtc_ack(1);
    if (pending & 1)
        return;
    if (pending & 0x10)
        return;
    if (pending & 0x200)
        return;
    if (pending & 0x10000)
        return;
    if ((int)pending < 0)
        return;
    if (again)
        rsx_wr32(0x140, (rsx_rd32(0x140) & ~3) | 1);
}

static void rsx_eic_handler(void *, void *, void *arg)
{
    rsx_eic *e = (rsx_eic *)arg;
    if (g_rsx_device_id == 255)
        return;
    rw_spin_lock::writer_lock g(&e->m_lock);
    rsx_timer *t = rsx_handler_timer();
    if (t)
        t->starts[0] = rsx_time_base();
    rsx_wr32(0x2500, rsx_rd32(0x2500) & ~1);
    u32 pending = rsx_rd32(0x88000);
    for (u32 n = 0; pending != 0; n++) {
        if (pending & 0x100000)
            rsx_get_device()->m_bus->handle_interrupt();
        if (pending & 0x10000) {
            rsx_wr32(0x88008, rsx_rd32(0x88008) & ~0x10000);
            rsx_wr32(0x1800084, 0);
            io_irq_outlet *o = e->outlet(4);
            if (__builtin_expect(o != 0, 1))
                io_irq_outlet_raise(o);
        }
        if (pending & 0x1000) {
            rsx_wr32(0x200100, rsx_rd32(0x200100));
        }
        if (pending & 0x100)
            TIMED(2, rsx_get_device()->m_video->handle_interrupt());
        if (pending & 0x10) {
            rsx_wr32(0x88008, rsx_rd32(0x88008) & ~0x10);
            TIMED(3, rsx_get_device()->m_audio->route());
        }
        if (pending & 1)
            rsx_eic_handle_engines();
        pending = rsx_rd32(0x88000);
        if (n == 21)
            break;
    }
    t = rsx_handler_timer();
    if (t)
        t->totals[0] += rsx_time_base() - t->starts[0];
    rsx_wr32(0x2500, rsx_rd32(0x2500) | 1);
    rsx_wr32(0x88004, rsx_rd32(0x88004) | 1);
}
