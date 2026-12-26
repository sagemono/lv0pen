#ifndef LV1_VUART_SYS_H
#define LV1_VUART_SYS_H

#include "ref.h"
#include "spin_lock.h"
#include "io_irq.h"
#include "cellos_std.h"

typedef unsigned char u8;
typedef unsigned short u16;

class vuart_port;

class vuart_listener {
public:
    virtual ~vuart_listener() { }
    virtual void changed(vuart_port *p) = 0;
};
typedef callback_node<vuart_listener> vuart_listener_node;

template <class T> class member_listener : public vuart_listener {
public:
    T *m_obj;
    void (T::*m_fn)(vuart_port *p);

    member_listener(T *obj, void (T::*fn)(vuart_port *)) : m_obj(obj), m_fn(fn) { }
    void changed(vuart_port *p) { (m_obj->*m_fn)(p); }
};

class vuart_port : public auto_release_object {
public:
    lf_list m_listeners;
    char pad38[0x48 - 0x38];
    vuart_port *m_peer;
    spin_lock m_lock;
    char pad54[0x70 - 0x54];
    u64 m_rx_buf_size;
    u64 m_rx_bytes;
    char pad80[0x88 - 0x80];

    vuart_port(u64 *status, u64 size);
    virtual ~vuart_port();

    u64 write(const void *buf, u64 size, u64 *done);
    u64 read(void *buf, u64 size, u64 *done);
    u64 connect(vuart_port *other);

    void notify()
    {
        u64 *prev = &m_listeners.m_head;
        u64 cur = *prev;
        while (__builtin_expect(cur != 0, 1)) {
            vuart_listener_node *n = (vuart_listener_node *)(cur & ~1UL);
            u64 next = n->m_next;
            bool marked = next & 1;
            if (__builtin_expect(marked, 0)) {
                next &= ~1UL;
                if (__builtin_expect(lf_list::compare_and_swap(prev, cur, next) != cur, 0)) {
                    prev = &m_listeners.m_head;
                    cur = *prev;
                    continue;
                }
                n->release();
                cur = next;
                continue;
            }
            prev = &n->m_next;
            n->callback()->changed(this);
            cur = next;
        }
    }
    void set(u64 *field, u64 v)
    {
        {
            spin_lock::lock g(&m_lock);
            *field = v;
        }
        notify();
    }
    u64 get(u64 *field)
    {
        spin_lock::lock g(&m_lock);
        return *field;
    }
};

class lpar_vuart_port : public vuart_port {
public:
    u64 m_tx_trigger;
    u64 m_rx_trigger;
    u64 m_interrupt_mask;

    u64 interrupt_status();
};

extern spin_lock g_vuart_lock;

static inline vuart_port *live_peer(vuart_port *p)
{
    spin_lock::guard g(&g_vuart_lock);
    vuart_port *peer = p->m_peer;
    if (__builtin_expect(peer != 0, 1) && __builtin_expect((peer->m_count >> 2) != 0, 1))
        return peer;
    return 0;
}

template <class T> class counted_ptr {
public:
    T *m_ptr;

    counted_ptr() : m_ptr(0) { }
    counted_ptr &operator=(T *p)
    {
        if (p != 0)
            p->add_ref();
        T *old = m_ptr;
        m_ptr = p;
        if (old != 0)
            old->release();
        return *this;
    }
    operator T *() const { return m_ptr; }
    T *operator->() const { return m_ptr; }
};

struct sysmgr_header {
    u8 service;
    u8 version;
    u16 reserved2;
    u16 reserved4;
    u16 checksum;
    u32 port;
    u16 size;
    u16 capacity;
};
u16 sysmgr_checksum(sysmgr_header *h);
bool sysmgr_checksum_ok(sysmgr_header *h);

struct sysmgr_iov {
    sysmgr_header *header;
    void *payload;
    u32 size;
};
#ifdef SYSMGR_CHANNEL_IMPL
class sysmgr_channel {
public:
    u32 m_state;
    char *m_regs;
    union {
        sysmgr_header m_rx_header;
        char m_rx_buf[2048];
    };
    sysmgr_iov m_rx;
    volatile u32 m_tx_lock;

    sysmgr_channel(char *regs);
    bool busy();
    u64 receive(sysmgr_iov *m);
    void on_interrupt(void *source, bool *unmask);
    u64 send(sysmgr_iov *m);
};
#else
class sysmgr_channel {
public:
    char pad0[8];
    char *m_regs;

    void send(sysmgr_iov *m);
};
#endif
extern sysmgr_channel *g_sysmgr_channel;

class system_vuart_port : public vuart_port {
public:
    vuart_listener_node *m_listener;
    int m_index;

    system_vuart_port(u64 *status, u64 size);
    ~system_vuart_port();
};

class console_vuart_port : public vuart_port {
public:
    console_vuart_port(u64 *status, u64 size);
    ~console_vuart_port();
};

class system_vuart {
public:
    spin_lock m_lock;
    counted_ptr<vuart_port> m_ports[5];
    union {
        sysmgr_header m_header;
        char m_buf[2048];
    };
    counted_ptr<vuart_port> m_console;

    system_vuart();
    void on_data(vuart_port *p);
    vuart_port *create_port(unsigned int index);
    vuart_port *console_peer();
    void send(sysmgr_header *m);

    vuart_port *port(int n)
    {
#ifdef SYSTEM_VUART_UNIT
        if (__builtin_expect(n > 4, 0))
#else
        if (__builtin_expect(n < 0 || n > 4, 0))
#endif
            return 0;
        return m_ports[n];
    }
};
extern system_vuart *g_system_vuart;

#endif
