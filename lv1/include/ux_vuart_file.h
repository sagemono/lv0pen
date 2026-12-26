#ifndef LV1_UX_VUART_FILE_H
#define LV1_UX_VUART_FILE_H

#include "ux_fs.h"
#include "ux_event_handler.h"

enum { VUART_NO_PORT = 256 };

int pmpi_open_virtual_uart(int kind, u64 port, u64 size);
int pmpi_write_virtual_uart(u64 port, u64 buf, u64 size, u64 *done);
int pmpi_read_virtual_uart(u64 port, u64 buf, u64 size, u64 *done);
int pmpi_get_virtual_uart_param(u64 port, int param, u64 *value);
int pmpi_set_virtual_uart_param(u64 port, int param, u64 value);
int pmpi_connect_virtual_uart(int kind, u64 port, u64 a, u64 b);
int pmpi_connect_sc_virtual_uart(int kind, u64 port, u64 a);
int pmpi_close_virtual_uart(int kind, u64 port);

class vuart_file : public fs_file {
public:
    vuart_file(const char *name, u64 size, int kind);
    virtual ~vuart_file();
    virtual void orphan();
    virtual int open();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual bool readable();
    virtual bool writable();
    virtual bool has_exception();
    virtual int wait(select_waiter *w, int kind);
    virtual void wake(int kind);
    virtual void pread(void *buf, u64 offset, u64 size);

    void clear_irq_mask(u64 bits);
    void set_irq_mask(u64 bits);

    u64 m_port;
    u64 m_irq_mask;
    u8 m_connected;
    select_waiter *m_waiter;
    int m_kind;
};

class hv_vuart_file : public vuart_file {
public:
    hv_vuart_file(const char *name, u64 size, u64 peer, u64 peer_port);
    virtual ~hv_vuart_file();
    virtual int open();

    u64 m_peer;
    u64 m_peer_port;
};

class vuart_dispatcher : public ux_irq_thread {
public:
    vuart_dispatcher();
    virtual ~vuart_dispatcher() { }
    virtual void handle();

    vuart_file *m_files[VUART_NO_PORT];
    u64 m_line;
    u64 m_pending[4];
    u64 m_taken[4];
};
extern vuart_dispatcher *g_vuart_dispatch;

#endif
