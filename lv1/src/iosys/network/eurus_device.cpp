#define GELIC_INIT
#define EURUS_DEVICE_INIT
#include "gelic.h"
#include "addr_pair.h"
#include "memory_segment.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

eurus_device::~eurus_device()
{
}

int eurus_device::send(u64 a, u64 b, u64)
{
    if (m_buffer == 0)
        return -6;
    return g_eurus_cmd->send_raw(a, b);
}

int eurus_device::connect(u64 id)
{
    lpar_object *po = (lpar_object *)table_get(&t_partition->m_objects, id);
    io_irq_outlet *o = 0;
    if (__builtin_expect(po != 0, 1) && po->m_class == g_io_irq_outlet_class)
        o = (io_irq_outlet *)po;
    if (__builtin_expect(o != 0, 1)) {
        bool valid;
        {
            spin_lock::lock g(&o->m_lock);
            valid = o->m_valid;
        }
        if (valid) {
            m_outlet = o;
            return 0;
        }
    }
    m_outlet = 0;
    return -6;
}

int eurus_device::port_usable(u32 port)
{
    net_manager *n = g_net_state;
    if (port > 2 || !n->m_port_present[port])
        return 0;
    bool ok = true;
    switch (port) {
    case 0:
        if (m_region_code == 14)
            ok = m_region != 0;
        break;
    case 1:
    case 2:
        break;
    default:
        ok = false;
    }
    return ok;
}

int eurus_device::start(u64 a, u64 b)
{
    int r = (int)0xFFFF8000;
    switch (m_state) {
    case 3:
        if (b != 0) {
            r = -16;
            break;
        }
        g_eurus_queue->clear();
        m_state = 4;
        r = 0;
        break;
    case 4:
    case 6:
        r = -16;
        break;
    case 5:
        m_state = 0;
        return g_eurus_queue->load(a, b);
    case 2:
        r = -9;
        break;
    case 1:
        return g_eurus_queue->load(a, b);
    case 0: {
        r = g_eurus_dma->start();
        if (r != 0)
            break;
        r = g_eurus_queue->load(a, b);
        if (r != 0)
            break;
        eurus_listener *l = g_eurus_queue;
        if (l == 0) {
            r = -17;
            break;
        }
        eurus_dma *d = g_eurus_dma;
        if (d->m_listener != 0) {
            d->m_listener = l;
            break;
        }
        gelic_rx_ring *q = d->m_rx;
        d->m_listener = l;
        d->m_port->m_card->start_rx_dma(q->first()->m_bus);
        break;
    }
    }
    return r;
}

int eurus_device::set_buffer(u64 addr, u64 size, u64)
{
    memory_segment *s = (memory_segment *)segments_of(t_partition)->get_containing(addr, 0);
    if (__builtin_expect(s == 0, 0))
        goto none;
    {
    u64 base = s->m_key;
    if (__builtin_expect(s->m_class_name != g_memory_segment_kind, 0))
        return -8;
    page_store *t = s->m_store;
    u64 off = addr - base;
    if (__builtin_expect(t == 0, 0))
        goto none;
    int shift = t->m_shift;
    u64 real = (u64)t->m_pages.get()[off >> shift];
    real += off & ((1UL << shift) - 1);
    m_size = size;
    m_buffer = real;
    return g_eurus_cmd->set_ring(real, size);
    }
none:
    return -6;
}

struct eurus_link { u64 region, version, mac, bssid; } __attribute__((may_alias));
static inline void clear_link(eurus_link *l)
{
    l->region = 0;
    l->version = 0;
    l->mac = 0;
    l->bssid = 0;
}

template <class T> static inline int eurus_create(T *&g)
{
    int status = 0;
    if (g == 0) {
        T *p = new (std::nothrow) T(&status);
        g = p;
        if (p == 0)
            return -2;
    }
    return status;
}

eurus_device::eurus_device(int *status) : m_outlet(0), m_size(0), m_buffer(0), m_state(0)
{
    if ((*status = eurus_create(g_eurus_buffer_pool)) != 0)
        return;
    if ((*status = eurus_create(g_eurus_dma)) != 0)
        return;
    if ((*status = eurus_create(g_eurus_cmd)) != 0)
        return;
    if ((*status = eurus_create(g_eurus_queue)) != 0)
        return;
    if ((*status = eurus_create(g_eurus_scan)) != 0)
        return;
    clear_link((eurus_link *)&m_region);
    if (!g_net_state->m_wireless)
        m_state = 6;
}
