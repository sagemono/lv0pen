#define SPIN_LOCK_LATE_LOCK
#define SYSTEM_VUART_UNIT
#include "vuart_sys.h"
#include "console.h"

system_vuart *g_system_vuart;

system_vuart_port::~system_vuart_port()
{
    m_listener = 0;
}

system_vuart_port::system_vuart_port(u64 *status, u64 size)
    : vuart_port(status, size)
{
    m_listener = 0;
    m_index = -1;
}

vuart_port *system_vuart::console_peer()
{
    return live_peer(m_ports[4]);
}

void system_vuart::send(sysmgr_header *m)
{
    vuart_port *p = port(m->port & 0x7FFFFFFF);
    if (__builtin_expect(p == 0, 0))
        return;
    u64 done = 0;
    p->write(m, sizeof(*m) + m->size, &done);
}

void system_vuart::on_data(vuart_port *p)
{
    u64 n = p->get(&p->m_rx_bytes);
    if (n < 16)
        return;
    spin_lock::late_lock g(&m_lock);
    sysmgr_header *h = &m_header;
    u64 done = 0;
    p->read(m_buf, n, &done);
    h->port = ((system_vuart_port *)p)->m_index;
    sysmgr_iov m;
    m.header = h;
    m.payload = m_buf + 16;
    m.size = 2032;
    g_sysmgr_channel->send(&m);
}

static inline int compare_and_swap_int(int *p, int expected, int v)
{
    int old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
    return old;
}

vuart_port *system_vuart::create_port(unsigned int index)
{
    if (index > 4)
        return 0;
    u64 status = 0;
    system_vuart_port *p = new (std::nothrow) system_vuart_port(&status, 2048);
    if (status != 0)
        return 0;
    vuart_listener_node *n = new (sizeof(member_listener<system_vuart>))
        vuart_listener_node(&p->m_listeners, (member_listener<system_vuart> *)0,
                            this, &system_vuart::on_data);
    if (n == 0)
        return 0;
    if (lf_list::compare_and_swap((u64 *)&p->m_listener, 0, (u64)n) != 0) {
        p->m_listeners.remove(n);
        return 0;
    }
    compare_and_swap_int(&p->m_index, -1, index);
    m_ports[index] = p;
    return p;
}

system_vuart::system_vuart()
{
    memset_stub(m_buf, 0, sizeof m_buf);
    if (!rsx_console_enabled())
        return;
    for (unsigned int i = 0; i <= 4; i++)
        m_ports[i] = create_port(i);
    u64 status = 0;
    m_console = new (std::nothrow) console_vuart_port(&status, 2048);
    m_console->connect(m_ports[4]);
}

void system_vuart_init()
{
    g_system_vuart = new (std::nothrow) system_vuart;
}
