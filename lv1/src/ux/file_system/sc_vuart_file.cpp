#include "ux_vuart_file.h"

#define SC_VUART_FILE "../src/UX/file_system/vuart/sc_vuart_file.cc"

class sc_vuart_file : public vuart_file {
public:
    sc_vuart_file(const char *name, u64 size, u64 peer) __attribute__((used));
    virtual ~sc_vuart_file();
    virtual int open();

    u64 m_peer;
};

sc_vuart_file::sc_vuart_file(const char *name, u64 size, u64 peer)
    : vuart_file(name, size, 1)
{
    m_peer = peer;
}

sc_vuart_file::~sc_vuart_file()
{
}

int sc_vuart_file::open()
{
    int rc = vuart_file::open();
    if (m_connected || rc != 0)
        return rc;
    if (pmpi_connect_sc_virtual_uart(1, m_port, m_peer) != 0) {
        rc = -32;
        UX_ERROR(SC_VUART_FILE, 49, "new syscon protcol is not supported\n");
        fs_file::close(0);
        return rc;
    }
    pmpi_set_virtual_uart_param(m_port, 1, m_io_max - 1);
    g_vuart_dispatch->m_files[m_port] = this;
    set_irq_mask(4);
    m_connected = 1;
    return rc;
}
