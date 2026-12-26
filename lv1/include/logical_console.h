#ifndef LV1_LOGICAL_CONSOLE_H
#define LV1_LOGICAL_CONSOLE_H

#include "io_irq.h"
#include "rw_spin_lock.h"
#include "strong_ref.h"
#include "cellos_std.h"
#include "loader_param.h"

extern "C" void abort() __attribute__((noreturn));

typedef unsigned short u16;

#define LV1_EMPTY                       (-10)
#define LV1_WRONG_STATE                 (-11)
#define LV1_CONDITION_NOT_SATISFIED     (-16)
#define LV1_ILLEGAL_PARAMETER_VALUE     (-17)
#define LV1_NOT_IMPLEMENTED             (-20)

class console_ring {
public:
    u64 *m_size;
    u64 *m_used;
    u64 *m_head;
    u64 *m_tail;
    char *m_data;
    u64 *m_block;
    bool m_flag;
    int m_count;

    console_ring(u64 size);
    ~console_ring();
    int write(const void *src, u64 n, u64 *done);
    int read(void *dst, u64 n, u64 *done);
    int get(char *c);
};

class typed_object : public auto_release_object {
public:
    const char *m_class;

    typed_object(const char *c) : m_class(c) { }
    virtual ~typed_object();
};

#ifdef CONSOLE_DEVICE_IMPL
class console_device {
public:
    console_device(class console_port *p);
    virtual ~console_device() { }
    virtual int receive(void *buf, u64 size, u16 *len) = 0;
    virtual int send(const void *buf, u64 len, u16 *status) = 0;
    virtual int init() = 0;
    virtual int v5() = 0;
    virtual int v6() = 0;
    virtual int v7() = 0;
    virtual int poll(void *buf, u64 size, u16 *len);
    virtual void v9();
    virtual void arm_timer();
    virtual u32 read_bridge(u64 off);
    class console_port *m_port;
    rw_spin_lock m_lock;
    u64 m_interval;
    u64 m_deadline;
    struct sw_timer *m_timer;
    class southbridge *m_bridge;
    bool m_busy;

    console_device(class console_port *p, u64 interval, int bridge);
    void write_bridge(u64 off, u32 v);
    void delay(u64 usec);
};
#else
class console_device {
public:
    virtual ~console_device();
    virtual int receive(void *buf, u64 size, u16 *len);
    virtual int send(const void *buf, u64 len, u16 *status);
    virtual int init();
    virtual void v5();
    virtual void v6();
    virtual void v7();
    virtual int poll(void *buf, u64 size, u16 *len);
    char pad8[56 - 8];
    bool m_busy;
};
#endif

class console_port {
public:
    u64 m_index;
    char *m_tx;
    char *m_rx;
    u16 m_rx_len;
    u16 m_rx_id;
    u64 m_rx_lpar;
    rw_spin_lock m_lock;
    console_device *m_device;
    bool m_open;
    bool m_ready;

    console_port(u64 index);
#ifdef CONSOLE_PORT8_UNIT
    console_port(u64 index, u64 unused, int bus) __asm__("_ZN12console_portC1Em");
#endif
    int flush();
    int deliver(console_ring *b, u16 id, u64 lpar);
    int receive();
    int request(u64 arg);
    int transmit(console_ring *b, u16 id, u64 lpar, bool all);
};

#define CONSOLE_PORTS 22
extern console_port *g_console_ports[CONSOLE_PORTS];

int find_console_port(u64 index, console_port **port);
console_port *hypervisor_console_port();

class logical_console : public typed_object {
public:
    u64 m_lpar_id;
    u16 m_id;
    console_port *m_port;
    u64 m_out_size;
    u64 m_in_size;
    console_ring *m_out;
    console_ring *m_in;
    strong_ref<io_irq_outlet> m_out_outlet;
    strong_ref<io_irq_outlet> m_in_outlet;
    bool m_open;

    logical_console(u64 lpar, u16 id, console_port *port, u64 out_size, u64 in_size,
                    console_ring *out, console_ring *in, strong_ref<io_irq_outlet> out_outlet,
                    strong_ref<io_irq_outlet> in_outlet);
    virtual ~logical_console();

    u64 pending();
    int flush();
    int read(u64 n, void *dst, u64 *done);
    int write(u64 n, const void *src, u64 *done);
    int receive();
    int transmit(bool all);
    int transmit_all();
};

class console_node : public auto_release_object {
public:
    strong_ref<console_node> m_next;
    strong_ref<console_node> m_prev;
    strong_ref<logical_console> m_console;

    console_node() : m_next(this), m_prev(this), m_console(0) { }
    console_node(strong_ref<logical_console> c) : m_next(this), m_prev(this), m_console(c) { }
    virtual ~console_node()
    {
        m_next = 0;
        m_prev = 0;
        m_console = 0;
    }

    logical_console *find(u64 lpar, u16 id);
    int remove_partition(u64 lpar);
    int remove(strong_ref<logical_console> c);
    int insert(strong_ref<logical_console> c);
};

class logical_console_table {
public:
    rw_spin_lock m_lock;
    strong_ref<console_node> *m_buckets;
    bool m_allow_large_id;

    logical_console_table() : m_buckets(0), m_allow_large_id(false) { }

    static u64 bucket(u64 lpar, u64 id) { return ((u32)id * 2 + (u32)lpar) % 8; }

    bool allow_large_id();
    logical_console *lookup(u64 lpar, u16 id);
    logical_console *find(u64 lpar, u16 id);
    void reset();
    int remove_partition(u64 lpar);
    u64 destroy(u64 lpar, u64 id);
    u64 construct(u64 lpar, u64 id, u64 port, u64 flags, u64 out_size, u64 in_size,
                  u64 out_outlet, u64 in_outlet, logical_console **out);
};

logical_console_table *get_logical_console_table();
int logical_console_init();

static inline bool dbgcard_dgbe(unsigned char *state)
{
    if (*state == 1)
        return true;
    if (*state == 2)
        return false;
    u64 v = 6;
    loader_param_get(loader_params(), "sys.dbgcard.dgbe", &v);
    if (v != 6) {
        *state = 1;
        return true;
    }
    *state = 2;
    return false;
}

#endif
