#include "ux_socket.h"

pme_port_table::pme_port_table()
{
}

void pme_port_table::set(u64 port, ux_socket *s)
{
    m_ports[port].socket = s;
}

void pme_port_table::clear(u64 port)
{
    m_ports[port].socket = 0;
}

ux_socket *pme_port_table::get(u64 port)
{
    return m_ports[port].socket;
}

void pme_port_table::reset()
{
    memset_stub(this, 0, sizeof(*this));
}
