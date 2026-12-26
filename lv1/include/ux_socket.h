#ifndef LV1_UX_SOCKET_H
#define LV1_UX_SOCKET_H

#include "ux_fs.h"
#include "ux_region_manager.h"

class ux_socket;

struct pme_port {
    ux_socket *socket;
    u8 listening;
};
class pme_port_table {
public:
    pme_port_table();
    void set(u64 port, ux_socket *s);
    void clear(u64 port);
    ux_socket *get(u64 port);
    void reset();

    pme_port m_ports[64];
};
extern pme_port_table g_pme_ports;

class pending_conn : public ux_list_node {
public:
#ifdef UX_SOCKET_UNIT
    pending_conn() __attribute__((used)) { }
#else
    pending_conn();
#endif
    __attribute__((used)) virtual ~pending_conn();
};

class ux_socket : public fs_file {
public:
    ux_socket(const char *name, u64 io_max, int mode);
    virtual ~ux_socket();
    virtual int wait(select_waiter *w, int kind);
    virtual void wake(int kind);
    virtual bool is_bound();
    virtual bool is_connected();
    virtual bool is_listening();
    virtual bool has_pending() = 0;
    virtual int bind(u64 addr, int len) = 0;
    virtual int listen(int backlog);
    virtual int accept(u64 addr, u64 lenp) = 0;
    virtual int connect(u64 addr, int len) = 0;
    virtual void set_connected();

    int enqueue(pending_conn *c);
    void dequeue(pending_conn *c);
    pending_conn *first_pending();

    int m_state;
    u64 m_port;
    int m_backlog;
    int m_npending;
    pending_conn m_pending;
    select_waiter *m_waiter;
};

#endif
