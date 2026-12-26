#define CORE_PAGE_LIST_FULL
#include "ux_fs.h"
#include "ux_region_manager.h"

class core_page_pool {
public:
    int free(u64 addr, unsigned int npages);
};
extern core_page_pool *const g_page_pool;

struct page_run : public ux_list_node {
    u64 m_18;
    u64 m_addr;
    u64 m_npages;
};

class ux_socket;
struct pme_port {
    ux_socket *socket;
    u8 listening;
};
class pme_port_table {
public:
    void set(u64 port, ux_socket *s);
    void clear(u64 port);
    ux_socket *get(u64 port);

    pme_port m_ports[64];
};
extern pme_port_table g_pme_ports;

struct pme_sockaddr {
    u16 family;
    u64 port;
    u64 info;
};

class pending_conn : public ux_list_node {
public:
    pending_conn();
    virtual ~pending_conn();

    ux_socket *m_socket;
    u64 m_info;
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
    virtual int accept(pme_sockaddr *addr, u64 lenp) = 0;
    virtual int connect(u64 addr, int len) = 0;
    virtual void set_connected();

    int enqueue(pending_conn *c);
    void dequeue(pending_conn *c);
    pending_conn *first_pending();

    int m_state;
    u64 m_port;
    int m_backlog;
    int m_npending;
    ux_list_node m_pending;
    select_waiter *m_waiter;
};

class pme_msg : public ux_list_node {
public:
    pme_msg() : m_size(0), m_pages(0) { }
    virtual ~pme_msg();

    u64 m_size;
    u64 m_data[4];
    ux_list_node *m_pages;
};

class connect_request : public pending_conn {
public:
    connect_request(ux_socket *s, u64 info)
    {
        m_info = info;
        m_socket = s;
    }
    virtual ~connect_request() { }
};

class socket_pme_msg : public ux_socket {
public:
    __attribute__((used)) socket_pme_msg(const char *name, u64 io_max, socket_pme_msg *peer)
        : ux_socket(name, io_max, 514), m_listener(0), m_request(0), m_peer(peer)
    {
    }
    virtual ~socket_pme_msg() { }

    int close(bool *last);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual bool readable();
    virtual bool writable() { return is_connected(); }
    virtual bool has_exception() { return false; }
    virtual void pread(void *, u64, u64) { }
    virtual bool has_pending() { ux_list_node *h = &m_pending; int e = h->m_next == h; return !e; }
    virtual int bind(u64 addr, int len);
    virtual int accept(pme_sockaddr *addr, u64 lenp);
    virtual int connect(u64 addr, int len);
    virtual void set_connected()
    {
        if (m_listener != 0) {
            m_listener = 0;
            m_request = 0;
        }
        ux_socket::set_connected();
    }

    ux_socket *m_listener;
    pending_conn *m_request;
    socket_pme_msg *m_peer;
    pme_msg m_queue;
};

static inline Process *current_process()
{
    return current_pthread()->m_process;
}

bool socket_pme_msg::readable()
{
    ux_list_node *q = &m_queue;
    bool queued = q->m_next != q;
    bool ready = queued;
    if (ready || (is_listening() && has_pending()))
        return true;
    if (is_listening())
        return false;
    long c = is_connected();
    bool r = c > 0;
    return !r;
}

int socket_pme_msg::close(bool *last)
{
    if (m_port != 0) {
        g_pme_ports.m_ports[m_port].listening = 0;
        g_pme_ports.clear(m_port);
        m_port = 0;
        for (ux_list_node *l = m_pending.m_next; l != &m_pending; l = m_pending.m_next) {
            pending_conn *c = (pending_conn *)l;
            c->m_socket->wake(-25);
            dequeue(c);
            delete c;
        }
    }
    if (m_state == 4) {
        m_listener->dequeue(m_request);
        delete m_request;
        m_state = 0;
        m_listener = 0;
        m_request = 0;
    }
    if (m_peer != 0) {
        m_peer->m_state = 6;
        m_peer->wake(0);
        m_state = 6;
        m_peer->m_peer = 0;
        m_peer = 0;
    }
    while (m_queue.m_next != &m_queue) {
        ux_list_node *m = m_queue.m_next;
        m->unlink();
        delete m;
    }
    fs_file::close(0);
    if (last != 0)
        *last = true;
    return 0;
}

pme_msg::~pme_msg()
{
    if (m_pages != 0) {
        core_page_list pages(0, 0);
        ux_list_node *l = m_pages;
        l->link_before(&pages);
        page_run *r = (page_run *)l;
        while ((ux_list_node *)&pages != r) {
            g_page_pool->free(r->m_addr, r->m_npages);
            page_run *next = (page_run *)r->m_next;
            r->m_npages = 0;
            r->m_addr = 0;
            r->unlink();
            delete r;
            r = next;
        }
        m_pages = 0;
    }
}

int socket_pme_msg::bind(u64 addr, int len)
{
    int rc = -11;
    if (__builtin_expect(len == 24, 0)) {
        pme_sockaddr sa;
        rc = -256;
        if (current_process()->copy_user(addr, (char *)&sa, 24, 8, 0, 0) == 0) {
            rc = -11;
            if (sa.family == 31) {
                rc = -14;
                if (__builtin_expect(sa.port - 1 <= 62, 0)) {
                    rc = -15;
                    if (g_pme_ports.get(sa.port) == 0) {
                        g_pme_ports.set(sa.port, this);
                        rc = 0;
                        m_port = sa.port;
                        m_state = 1;
                    }
                }
            }
        }
    }
    return rc;
}

int socket_pme_msg::read(u64 addr, u64 size, u64, u64 *done)
{
    if (m_queue.m_next == &m_queue && !is_connected()) {
        if (m_state != 6)
            return -27;
        *done = 0;
        return 0;
    }
    PThread *t = current_pthread();
    Process *p = t->m_process;
    u64 n = size;
    if (n > 48)
        n = 48;
    char in[n];
    if (p->copy_user(addr, in, n, 8, 0, 0) != 0)
        return -256;

    ux_list_node *l = m_queue.m_next;
    while (l == &m_queue) {
        select_waiter *w = new (std::nothrow) select_waiter((PThread *)t);
        if (select_waiter_status(w) != 0)
            return -18;
        int r = wait(w, 0);
        delete w;
        if (r != 0) {
            if (r != 2)
                UX_ERROR("../src/UX/socket/socket_pme_msg.cc", 500,
                         "something illegal happens during wait()\n");
            return -13;
        }
        if (m_state == 6) {
            l = l->m_next;
            if (l == &m_queue) {
                *done = 0;
                return 0;
            }
        } else {
            l = l->m_next;
        }
    }

    pme_msg *m = (pme_msg *)l;
    u64 msg_size = m->m_size;
    u64 npages = ((msg_size + g_page_size - 1) & -g_page_size) / g_page_size;
    vm_mapping *map = p->map_pages(npages);
    if (map == 0)
        return -9;
    u64 vaddr = map->m_vaddr;
    ux_list_node *pages = m->m_pages;
    if ((int)p->map_list(vaddr, msg_size, pages) == -2) {
        delete map;
        return -9;
    }
    m->m_pages = 0;
    map->link_pages(pages);
    u64 out[6];
    out[0] = vaddr;
    out[1] = msg_size;
    out[2] = m->m_data[0];
    out[3] = m->m_data[1];
    out[4] = m->m_data[2];
    out[5] = m->m_data[3];
    p->copy_user(addr, (char *)out, n, 8, 1, 0);
    *done = n;
    m->unlink();
    delete m;
    return 0;
}

int socket_pme_msg::connect(u64 addr, int len)
{
    int rc = -11;
    if (len == 24) {
        Process *p = current_process();
        pme_sockaddr sa;
        rc = -256;
        if (p->copy_user(addr, (char *)&sa, 24, 8, 0, 0) == 0) {
            rc = -11;
            if (sa.family == 31) {
                rc = -14;
                if (sa.port - 1 <= 62) {
                    rc = -25;
                    if (g_pme_ports.m_ports[sa.port].listening) {
                        ux_socket *listener = g_pme_ports.get(sa.port);
                        u64 info = p->m_858;
                        connect_request *c = new (std::nothrow) connect_request(this, info);
                        if (c != 0) {
                            m_request = c;
                            rc = listener->enqueue(c);
                            if (rc != 0) {
                                delete m_request;
                                m_request = 0;
                            } else {
                                m_listener = listener;
                                m_state = 4;
                                listener->wake(0);
                            }
                        } else {
                            rc = -9;
                            m_request = 0;
                        }
                    }
                }
            }
        }
    }
    return rc;
}

int socket_pme_msg::write(u64 addr, u64 size, u64, u64 *done)
{
    if (!is_connected())
        return -23;
    Process *p = current_process();
    u64 n = size;
    if (n > 48)
        n = 48;
    u64 hdr[6];
    if (p->copy_user(addr, (char *)hdr, n, 8, 0, 0) != 0) {
        *done = 0;
        return -256;
    }
    u64 page = g_page_size;
    u64 base = hdr[0];
    if (base % page != 0)
        return -11;
    u64 msg_size = hdr[1];
    pme_msg *m = new (std::nothrow) pme_msg;
    if (m == 0) {
        *done = 0;
        return -9;
    }
    m->m_size = msg_size;
    __builtin_memcpy(m->m_data, &hdr[2], sizeof m->m_data);
    if (!p->region_is(base, (page + msg_size - 1) & -page)) {
        delete m;
        return -256;
    }
    m->m_pages = (ux_list_node *)p->unmap_keep(base, false);
    socket_pme_msg *peer = m_peer;
    *done = n;
    peer->m_queue.link_before(m);
    peer->wake(0);
    return 0;
}

int socket_pme_msg::accept(pme_sockaddr *addr, u64 lenp)
{
    Process *p = current_process();
    u32 len;
    p->copy_user(lenp, (char *)&len, 4, 4, 0, 0);
    if (len > 24)
        len = 24;
    pme_sockaddr sa;
    if (addr != 0 && p->copy_user((u64)addr, (char *)&sa, len, 8, 0, 0) != 0)
        return -256;
    pending_conn *c = first_pending();
    socket_pme_msg *client = (socket_pme_msg *)c->m_socket;
    socket_pme_msg *s = new (std::nothrow) socket_pme_msg(0, 40, client);
    int rc = -9;
    if (fs_node_status(s) == 0) {
        rc = p->add_file(s);
        if (rc < 0) {
            rc = -5;
            delete s;
        } else {
            s->open();
            s->m_peer = client;
            s->set_connected();
            client->m_peer = s;
            client->set_connected();
            sa.port = 0;
            sa.info = c->m_info;
            sa.family = 31;
            if (addr != 0)
                p->copy_user((u64)addr, (char *)&sa, len, 8, 1, 0);
            p->copy_user(lenp, (char *)&len, 4, 4, 1, 0);
            client->wake(0);
            dequeue(c);
            delete c;
        }
    }
    return rc;
}
