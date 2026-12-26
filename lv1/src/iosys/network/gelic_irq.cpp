#define GELIC_INIT
#define GELIC_IRQ_UNIT
#include "gelic.h"

void gelic_irq::handle(u32 st0, u32 st1, u32 st2)
{
    u32 s0 = st0 & 0xFFFCDFFF;
    gelic_reg(0) = s0;
    gelic_reg(4) = st1;
    gelic_reg(8) = st2;
    if ((st0 & 0x10) && (st1 & 1))
        g_gelic_dma->m_engine.m_halted = true;
    if (s0 & 0x40000000) {
        gelic_timer_owner *t = m_timer;
        if (t != 0 && m_left == 0)
            t->fire();
        else {
            long left = m_left;
            long n = left > 200000 ? 200000 : left;
            m_left = left - n;
            gelic_reg(0x40) = n / 10;
        }
    }
    if (s0 & 1)
        g_net_controller->phy_reset(st2);
    u32 hi = s0 & ~0x8U;
    u64 bits = (u64)hi << 32 | st1;
    net_port *p = m_port1;
    if (p->m_state == 2) {
        if (g_gelic_dma->m_current == p)
            m_events1 = bits & 0x0980002000000800UL;
        else
            m_events1 = bits & 0x0800002000000800UL;
        u64 ev = ((volatile gelic_irq *)this)->m_events1;
        if (ev & p->m_irq_mask) {
            if (p->m_status_indicator != (u64 *)-1)
                *p->m_status_indicator = ev;
            g_eurus_dma->interrupt();
        }
    }
    p = m_port0;
    if (p->m_state == 2) {
        if (g_gelic_dma->m_current == p)
            m_events = bits & p->m_irq_mask;
        else
            m_events = bits & p->m_irq_mask & 0xFE7BFFFFF7BEFFF2UL;
        u64 e = m_events | m_extra;
        m_extra = 0;
        m_events = e;
        if (m_link_changed) {
            m_link_changed = false;
            m_events = e | 0x20000000;
        }
    }
    if ((hi & 0x1000000) || (st1 & 0x410008))
        g_gelic_dma->tx_done();
    if (st1 & 0x410C000)
        m_port0->m_card->m_rx_running = 0;
}

gelic_irq::~gelic_irq()
{
    outlet_ref *o = &m_outlet;
    if (o->owner != 0)
        o->owner->detach(o);
}

int gelic_irq::disconnect_locked(u64)
{
    outlet_ref *out = &m_outlet;
    auto_release_object *a = out->owner;
    if (__builtin_expect(a == 0, 0) || __builtin_expect(a->m_count >> 2 == 0, 0))
        return -6;
    ((io_irq_outlet *)a)->m_on_eoi.remove(m_node);
    if (__builtin_expect(out->owner != 0, 1))
        out->owner->detach(out);
    m_node = 0;
    m_raised = false;
    m_pending = 0;
    return 0;
}

static inline gelic_timer_owner *swap_timer(gelic_timer_owner *volatile *p, gelic_timer_owner *expected,
                                            gelic_timer_owner *v)
{
    gelic_timer_owner *old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
    return old;
}

int gelic_irq::set_timer(gelic_timer_owner *t)
{
    if (swap_timer(&m_timer, 0, t) != 0 && swap_timer(&m_timer, t, t) != t)
        return -9;
    gelic_reg(0x40) = 0;
    return 0;
}

int gelic_irq::start_timer(gelic_timer_owner *t)
{
    if (swap_timer(&m_timer, 0, t) != 0 && swap_timer(&m_timer, t, t) != t)
        return -9;
    long left = t->m_delay;
    long n = left > 200000 ? 200000 : left;
    m_left = left - n;
    gelic_reg(0x40) = n / 10;
    return 0;
}

void gelic_irq::eoi(void *, bool *)
{
    spin_lock::holder l(&m_lock);
    m_raised = false;
}

void gelic_irq::disable()
{
    spin_lock::lock l(&m_lock);
    gelic_reg(0x10) = 0;
    gelic_reg(0x14) = 0;
    gelic_reg(0x18) = 0;
    m_enabled = false;
}

int gelic_irq::disconnect(net_port *port)
{
    spin_lock::holder l(&m_lock);
    return disconnect_locked((u64)port);
}

static inline io_irq_outlet *find_outlet(u64 id)
{
    lpar_object *po = (lpar_object *)table_get(&t_partition->m_objects, id);
    io_irq_outlet *o = 0;
    if (po != 0 && po->m_class == g_io_irq_outlet_class)
        o = (io_irq_outlet *)po;
    if (__builtin_expect(o == 0, 0))
        return 0;
    bool valid;
    {
        spin_lock::lock g(&o->m_lock);
        valid = o->m_valid;
    }
    return valid ? o : 0;
}

int gelic_irq::disconnect(u64 lpar, u64 id)
{
    spin_lock::lock l(&m_lock);
    io_irq_outlet *o = find_outlet(id);
    if (__builtin_expect(o != 0, 0) && o == live_outlet())
        return disconnect_locked(lpar);
    return -6;
}

int gelic_irq::connect(u64, u64 id)
{
    spin_lock::lock l(&m_lock);
    if (live_outlet() != 0)
        return -9;
    io_irq_outlet *o = find_outlet(id);
    if (m_outlet.owner != 0)
        m_outlet.owner->detach(&m_outlet);
    if (o != 0)
        o->attach(&m_outlet);
    io_irq_outlet *live = live_outlet();
    if (live == 0)
        return -6;
    irq_callback_node *n = new (sizeof(gelic_method<gelic_irq>))
        irq_callback_node(&live->m_on_eoi, (gelic_method<gelic_irq> *)0, this, &gelic_irq::eoi);
    if (n == 0) {
        m_node = 0;
        return -2;
    }
    m_pending = 0;
    m_node = n;
    m_raised = false;
    return 0;
}

void gelic_irq::interrupt()
{
    spin_lock::lock l(&m_lock);
    if (!m_enabled)
        return;
    gelic_reg(0x10) = 0;
    gelic_reg(0x14) = 0;
    gelic_reg(0x18) = 0;
    u32 s0 = gelic_reg(0);
    handle(s0, gelic_reg(4), gelic_reg(8));
    if (!m_holding) {
        m_holding = true;
        m_pending = 0;
        gelic_reg(0x3C) = 200;
        raise_port0(m_events);
        gelic_reg(0x10) = 0x80000000;
        return;
    }
    if (m_raised) {
        m_pending |= m_events;
        gelic_reg(0x10) = 0x80000000;
        return;
    }
    if (s0 == 0x80000000 && m_pending == 0) {
        m_holding = false;
        gelic_reg(0x3C) = 0;
        gelic_reg(0x10) = m_mask0 | 0x18000000;
        gelic_reg(0x14) = m_mask1 | 0xE000;
        gelic_reg(0x18) = m_mask2;
        return;
    }
    raise_port0(m_events | m_pending);
    m_pending = 0;
    gelic_reg(0x10) = 0x80000000;
}

long gelic_irq_handler(gelic_irq *g)
{
    g->interrupt();
    return 0;
}

#include "iosys_ioif.h"

gelic_irq::gelic_irq(int *status)
{
    m_mask0 = 0xC1801C76;
    m_holding = false;
    m_link_changed = false;
    m_port0 = g_net_state->m_port;
    m_raised = false;
    m_mask2 = 1024;
    m_mask1 = 0x41000D;
    m_enabled = true;
    m_node = 0;
    m_pending = 0;
    m_events = 0;
    m_events1 = 0;
    m_irq = 0;
    m_extra = 0;
    m_timer = 0;
    m_left = 0;
    if (m_port0 == 0 || (m_port1 = g_net_state->m_port8) == 0) {
        *status = -2;
        return;
    }
    *status = get_ioif()->device(0)->request_irq((long (*)(void *))gelic_irq_handler, this, 8,
                                                 &m_irq);
    if (!g_net_state->m_wireless)
        m_mask0 |= 1;
}
