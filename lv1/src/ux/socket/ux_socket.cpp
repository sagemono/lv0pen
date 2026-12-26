#define UX_SOCKET_UNIT
#include "ux_socket.h"

pme_port_table g_pme_ports;
namespace {
struct pme_ports_teardown {
    ~pme_ports_teardown() { g_pme_ports.reset(); }
};
pme_ports_teardown s_pme_ports_teardown;
}

int ux_socket::enqueue(pending_conn *c)
{
    int n = m_npending;
    switch (n == m_backlog) {
    case 0:
        break;
    default:
        return -25;
    }
    m_pending.link_before(c);
    m_npending = n + 1;
    return 0;
}

void ux_socket::dequeue(pending_conn *c)
{
    if (c == 0)
        return;
    m_npending--;
    c->unlink();
}

void ux_socket::set_connected()
{
    m_state = 5;
}

int ux_socket::listen(int backlog)
{
    m_state = 2;
    m_backlog = backlog;
    g_pme_ports.m_ports[m_port].listening = 1;
    return 0;
}

bool ux_socket::is_bound()
{
    return m_state == 1;
}

bool ux_socket::is_listening()
{
    return m_state == 2;
}

bool ux_socket::is_connected()
{
    return m_state == 5;
}

pending_conn *ux_socket::first_pending()
{
    if (m_npending == 0)
        return 0;
    return (pending_conn *)m_pending.m_next;
}

void ux_socket::wake(int kind)
{
    if (m_waiter == 0)
        return;
    if (select_waiter_status(m_waiter) == 0)
        m_waiter->notify(this, kind);
    m_waiter = 0;
}

int ux_socket::wait(select_waiter *w, int)
{
    m_waiter = w;
    return w->sleep();
}

inline pending_conn::~pending_conn()
{
}

ux_socket::ux_socket(const char *name, u64 io_max, int mode)
    : fs_file(name, io_max, 0, mode), m_state(0), m_port(0), m_backlog(0), m_npending(0), m_waiter(0)
{
}

ux_socket::~ux_socket()
{
}
