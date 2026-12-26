#include "ux_vuart_file.h"

hv_vuart_file::~hv_vuart_file()
{
}

hv_vuart_file::hv_vuart_file(const char *name, u64 size, u64 peer, u64 peer_port)
    : vuart_file(name, size, 0)
{
    m_peer = peer;
    m_peer_port = peer_port;
}

int hv_vuart_file::open()
{
    int rc = vuart_file::open();
    if (m_connected || rc != 0)
        return rc;
    pmpi_connect_virtual_uart(1, m_port, m_peer, m_peer_port);
    m_connected = 1;
    pmpi_set_virtual_uart_param(m_port, 1, m_io_max - 1);
    g_vuart_dispatch->m_files[m_port] = this;
    set_irq_mask(4);
    return rc;
}
