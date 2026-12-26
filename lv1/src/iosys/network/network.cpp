#include "net_port.h"
#include "net_segment_lock.h"
#define GELIC_INIT
#include "gelic.h"
#include "lpar_privilege.h"
#include "event_port.h"
#include "loader_param.h"
#include "console.h"
#include "ppe_tracer.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

class pmi_handler_base {
public:
    virtual ~pmi_handler_base() { }
};
class pmi_handler : public pmi_handler_base {
public:
    net_port *m_port8;
    net_port *m_port;
    bool m_wireless;
    bool m_eurus_present;
    bool m_wake_on_lan;
    bool m_ready;
    bool m_port_present[2];
    bool m_configured;
    u64 m_flags;
    u32 m_lock;

    pmi_handler(int *status);
    virtual ~pmi_handler();
};

int net_port::close()
{
    int rc = g_gelic_dma->stop_tx_dma(this);
    if (rc != 0)
        return rc;
    m_card->stop_rx_dma();
    if (m_irq)
        g_gelic_irq->disconnect(this);
    if (m_card != 0)
        delete m_card;
    memory_segment *seg = m_buffer;
    m_card = 0;
    m_irq_mask = 0;
    m_status_indicator = (u64 *)-1;
    if (seg != 0) {
        segment_lock g(&seg->m_lock);
        while (seg->m_done < seg->m_end) {
            g.release();
            seg->settle(seg->m_end);
            g.acquire();
        }
        m_buffer->remove_user();
        m_buffer = 0;
    }
    m_state = 3;
    return rc;
}

int net_port::open()
{
    int status;
    bool irq = m_irq;
    gelic_card *c = new (std::nothrow) gelic_card(&status, irq ^ 1, this);
    int rc = -2;
    if (c != 0) {
        rc = status;
        m_card = c;
        if (status == 0)
            m_state = 2;
    } else {
        m_card = 0;
    }
    return rc;
}

pmi_handler::~pmi_handler() { }

void net_manager::suspend(u32 flags)
{
    m_ready = false;
    if (flags & 0x400)
        g_net_controller->arm_wake_on_lan();
}

int net_manager::close_port(net_port *p, u64)
{
    if (p == 0)
        return -6;
    if (p->m_state != 2)
        return 0;
    if (m_port == p && !lpar_is_privileged(t_partition->m_entry.m_id) && m_wireless)
        g_eurus_scan->down();
    return p->close();
}

int net_manager::open_port(net_port *p, u64)
{
    if (p == 0)
        return -6;
    if (p->m_state == 2)
        return -9;
    if (m_port == p && !lpar_is_privileged(t_partition->m_entry.m_id) && m_wireless)
        g_eurus_scan->up();
    return p->open();
}

void net_manager::shutdown()
{
    {
        spin_lock::lock g(&m_lock);
        net_port *p = m_port;
        if (p != 0 && p->m_state == 2) {
            if (!lpar_is_privileged(t_partition->m_entry.m_id)) {
                switch ((int)__builtin_expect(m_wireless, 1)) {
                case 0:
                    break;
                default:
                    g_eurus_scan->down();
                }
            }
            p->close();
        }
    }
    g_eurus_cmd->clear();
}

template <class T> static inline int net_create(T *&g)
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

int network_init()
{
    int rc = net_create(*(pmi_handler **)&g_net_state);
    if (rc != 0)
        return rc;
    rc = net_create(g_net_controller);
    if (rc != 0)
        return rc;
    rc = net_create(g_eurus);
    if (rc != 0)
        return rc;
    ((pmi_handler *)g_net_state)->m_ready = true;
    return 0;
}

pmi_handler::pmi_handler(int *status)
{
    m_wireless = false;
    m_eurus_present = false;
    m_wake_on_lan = false;
    m_ready = false;
    m_flags = 0;
    m_lock = 0;
    m_port8 = 0;
    m_port_present[0] = false;
    m_port_present[1] = false;
    m_configured = false;
    m_port = 0;
    if (!(u8)loader_param_get(loader_params(), "sys.lv1.iosys.network", &m_flags)) {
        m_flags = 0;
    } else if (m_flags != 0) {
        if (m_flags & 1)
            console_puts("net: [vlan : off]\n");
        if (m_flags & 4)
            console_puts("net: [eurus port mirror : on]\n");
        if (m_flags & 8)
            console_puts("net: [sb port mirror : on]\n");
    }

    u64 model = 0;
    if (!(u8)loader_param_get(loader_params(), "sys.hw.model_emulate", &model)) {
        *status = -6;
        return;
    }
    u64 config = 0;
    if (!(u8)loader_param_get(loader_params(), "sys.hw.config", &config)) {
        *status = -6;
        return;
    }
    m_configured = true;
    if (config == ~0UL) {
        m_wireless = true;
        m_eurus_present = true;
        if (model == 2)
            m_flags |= 1;
    } else {
        if (config & 0x40000) {
            m_wireless = true;
            if (model == 2)
                m_flags |= 1;
        } else {
            m_wireless = false;
            m_flags |= 1;
        }
        if (config & (1UL << 51)) {
            if (model == 0) {
                m_port_present[0] = true;
                m_port_present[1] = true;
            }
        } else if (config & (1UL << 52)) {
            m_port_present[0] = true;
        }
        if (config & 0x80)
            m_eurus_present = true;
    }

    net_port *p = new (std::nothrow) net_port(false);
    if (p == 0) {
        m_port8 = 0;
        *status = -2;
        return;
    }
    m_port8 = p;
    p = new (std::nothrow) net_port(true);
    if (p == 0) {
        m_port = 0;
        *status = -2;
        net_port *first = m_port8;
        if (first != 0) {
            first->start();
            ::operator delete(first);
        }
        return;
    }
    m_port = p;
    u64 wake = 0;
    if ((u8)loader_param_get(loader_params(), "sys.wake_source", &wake) && (wake & 0x400))
        m_wake_on_lan = true;
    *status = 0;
}
