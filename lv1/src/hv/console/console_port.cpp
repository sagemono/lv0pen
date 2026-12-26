#include "logical_console.h"

console_port *g_console_ports[CONSOLE_PORTS];
u64 g_hypervisor_console;
u64 g_hypervisor_console_request;
extern u64 g_console_packet_size;

int console_port19_init(int bus);
int console_port21_init(int bus);
int console_port18_init(int bus);
int console_port8_init(int arg);
int console_discard(char *packet, u16 len);

#define CONSOLE_ID_REQUEST      0xFFFB

struct console_packet {
    u16 len;
    u16 id;
    u32 zero;
    u64 lpar;
};

template <class T> static inline T le(T v)
{
    T r = 0;
    char *d = (char *)&r;
    const char *s = (const char *)&v + sizeof(T) - 1;
    for (unsigned int i = sizeof(T); i != 0; i--)
        *d++ = *s--;
    return r;
}

int find_console_port(u64 index, console_port **port)
{
    if (index > CONSOLE_PORTS - 1)
        return LV1_ILLEGAL_PARAMETER_VALUE;
    *port = g_console_ports[index];
    return *port == 0 ? LV1_NO_ENTRY : 0;
}

int copy_console_port(u64 from, u64 to)
{
    if (from > CONSOLE_PORTS - 1 || to > CONSOLE_PORTS - 1)
        return LV1_ILLEGAL_PARAMETER_VALUE;
    g_console_ports[to] = g_console_ports[from];
    return 0;
}

int console_port::flush()
{
    return 0;
}

console_port *hypervisor_console_port()
{
    u64 i = g_hypervisor_console;
    if (i > CONSOLE_PORTS - 1)
        return 0;
    return g_console_ports[i];
}

int console_port::deliver(console_ring *b, u16 id, u64 lpar)
{
    if (m_rx_len != 0 && m_rx_id == id) {
        u64 n = (u64)m_rx_len - 16;
        if (m_rx_lpar == lpar) {
            u64 done = 0;
            b->write(m_rx + 16, n, &done);
            m_rx_len = 0;
        }
    }
    return 0;
}

console_port::console_port(u64 index)
    : m_index(index), m_tx(0), m_rx(0), m_rx_len(0), m_rx_id(0), m_rx_lpar(0), m_lock(),
      m_device(0), m_open(false), m_ready(false)
{
    g_console_ports[index] = this;
    m_tx = (char *)std::malloc(4096);
    if (m_tx == 0)
        return;
    m_rx = (char *)std::malloc(4096);
    if (m_rx == 0)
        operator delete(m_tx);
}

int console_ports_init(u64 bus)
{
    g_hypervisor_console = 23;
    g_hypervisor_console_request = 23;
    loader_param_table *t = loader_params();
    if (platform_mode_zero(t)) {
        console_port18_init(bus);
    } else {
        u64 v = 6;
        loader_param_get(loader_params(), "sys.dbgcard.dgbe", &v);
        if (v == 4)
            console_port21_init(bus);
        else if (v == 6)
            console_port18_init(bus);
        else if (v == 2)
            console_port19_init(bus);
        else
            console_port8_init(bus);
    }
    t = loader_params();
    u64 pc = 0;
    loader_param_get(t, "physical_console_0", &pc);
    if (pc != 0) {
        if (pc <= CONSOLE_PORTS - 1)
            g_console_ports[0] = g_console_ports[pc];
    }
    u64 hv = 0;
    loader_param_get(t, "hypervisor_console", &hv);
    if (hv != 0)
        g_hypervisor_console_request = hv;
    return 0;
}

int console_port::receive()
{
    if (m_device == 0)
        return LV1_NO_ENTRY;
    if (m_rx == 0)
        return LV1_RESOURCE_SHORTAGE;
    if (!m_open)
        return LV1_WRONG_STATE;
    rw_spin_lock::writer_lock g(&m_lock);
    u16 len = 0;
    int rc = LV1_EMPTY;
    m_device->receive(m_rx, (u16)g_console_packet_size, &len);
    if (len != 0) {
        console_packet *p = (console_packet *)m_rx;
        m_rx_len = le(p->len);
        m_rx_id = le(p->id);
        m_rx_lpar = le(p->lpar);
        strong_ref<logical_console> c;
        c = get_logical_console_table()->find(m_rx_lpar, m_rx_id);
        if (c != 0 && c->m_open) {
            c->receive();
            rc = 0;
        } else {
            rc = LV1_NO_ENTRY;
            m_rx_len = 0;
        }
    }
    return rc;
}

void console_port0_receive()
{
    console_port *p = g_console_ports[0];
    if (p != 0)
        while (p->receive() == -9)
            ;
}

int console_port::request(u64 arg)
{
    struct {
        console_packet h;
        u64 command;
        u64 arg;
    } m;
    m.h.len = le((u16)32);
    m.h.id = le((u16)CONSOLE_ID_REQUEST);
    m.h.zero = 0;
    m.h.lpar = le((u64)1);
    m.command = le((u64)13);
    m.arg = le(arg);
    u16 status = 0;
    return m_device->send(&m, 32, &status);
}

int console_port::transmit(console_ring *b, u16 id, u64 lpar, bool all)
{
    if (m_device == 0)
        return LV1_NO_ENTRY;
    if (m_tx == 0)
        return LV1_RESOURCE_SHORTAGE;
    if (!m_open)
        return LV1_WRONG_STATE;
    if (!all && m_index != 19)
        return LV1_NOT_IMPLEMENTED;
    rw_spin_lock::writer_lock g(&m_lock);
    u16 left = *b->m_used;
    while (left != 0) {
        u16 n = (u16)g_console_packet_size - 16;
        if (n <= left)
            all = true;
        else
            n = left;
        console_packet *p = (console_packet *)m_tx;
        p->len = le((u16)(n + 16));
        p->id = le(id);
        p->zero = 0;
        p->lpar = le(lpar);
        u64 done = 0;
        b->read(m_tx + 16, n, &done);
        u16 status = 0;
        int rc = m_device->send(m_tx, (u16)(n + 16), &status);
        if (!all) {
            if (rc == -9)
                b->write(m_tx + 16, n, &done);
            return rc;
        }
        if (rc != 0)
            while (m_device->send(m_tx, (u16)(n + 16), &status) != 0)
                ;
        if (status & 0x8000)
            while (m_device->m_busy)
                ;
        left -= n;
    }
    return 0;
}

void console_port0_poll()
{
    console_port *p = g_console_ports[0];
    if (p == 0)
        return;
    for (;;) {
        u16 len;
        p->m_device->poll(p->m_rx, (u16)g_console_packet_size, &len);
        if (len == 0)
            break;
        console_discard(p->m_rx, len);
    }
}
