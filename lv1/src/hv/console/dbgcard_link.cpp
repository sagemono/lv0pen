#include "memory_region.h"
#include "ref.h"
#include "strong_ref.h"
#include "rw_spin_lock.h"
#include "cellos_std.h"
#include "addr_pair.h"
#include "loader_param.h"
#include "cpu.h"
#include "event_port.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

typedef unsigned short u16;

class log_buffer {
public:
    u64 *m_size;
    u64 *m_used;
    u64 *m_head;
    u64 *m_tail;
    char *m_data;
    u64 *m_block;
    bool m_overwrite;
    spin_lock m_lock;

    void init(u64 size, char *buf);
    log_buffer(u64 size);
    int write(const char *src, u64 n, u64 *done);
    ~log_buffer();
    int get(char *c);
    int read(char *dst, u64 n, u64 *done);

    bool full() const { return *m_used == *m_size; }
    void advance(u64 *p)
    {
        if (*m_size - 1 == *p)
            *p = 0;
        else
            *p += 1;
    }
};

void log_buffer::init(u64 size, char *buf)
{
    m_block = 0;
    m_overwrite = true;
    m_lock.m_word = 0;
    m_size = (u64 *)buf;
    m_used = m_size + 1;
    m_head = m_used + 1;
    m_tail = m_head + 1;
    m_data = (char *)(m_tail + 1);
    *m_size = size - 32;
    *m_used = 0;
    *m_head = 0;
    *m_tail = 0;
}

log_buffer::log_buffer(u64 size)
    : m_size(0), m_used(0), m_head(0), m_tail(0), m_data(0), m_block(0),
      m_overwrite(false)
{
    m_block = (u64 *)std::malloc(size + 32);
    if (m_block != 0) {
        m_size = m_block;
        m_used = m_size + 1;
        m_head = m_used + 1;
        m_tail = m_head + 1;
        m_data = (char *)(m_tail + 1);
        *m_size = size;
        *m_used = 0;
        *m_head = 0;
        *m_tail = 0;
    }
}

int log_buffer::write(const char *src, u64 n, u64 *done)
{
    *done = 0;
    spin_lock::lock g(&m_lock);
    for (; n != 0; n--, src++) {
        if (full()) {
            if (!m_overwrite)
                return -2;
            m_data[*m_head] = *src;
            advance(m_head);
            *m_tail = *m_head;
        } else {
            m_data[*m_head] = *src;
            advance(m_head);
            *m_used += 1;
        }
        *done += 1;
    }
    return 0;
}

log_buffer::~log_buffer()
{
    if (m_block != 0)
        std::free(m_block);
}

int log_buffer::get(char *c)
{
    spin_lock::lock g(&m_lock);
    int r = -10;
    if (*m_used != 0) {
        *c = m_data[*m_tail];
        advance(m_tail);
        *m_used -= 1;
        r = 0;
    }
    return r;
}

int log_buffer::read(char *dst, u64 n, u64 *done)
{
    *done = 0;
    spin_lock::lock g(&m_lock);
    for (; n != 0; n--, dst++) {
        if (*m_used == 0)
            return -10;
        *dst = m_data[*m_tail];
        advance(m_tail);
        *m_used -= 1;
        *done += 1;
    }
    return 0;
}

class typed_object : public auto_release_object {
public:
    const char *m_class;

    typed_object(const char *c) : m_class(c) { }
    virtual ~typed_object();
};

class logical_console : public typed_object {
public:
    u64 m_lpar_id;
    u16 m_id;

    int flush();
    int read(u64 n, void *dst, u64 *done);
    int write(u64 n, const void *src, u64 *done);
    int transmit_all();
};
class logical_console_table {
public:
    u64 destroy(u64 lpar, u64 id);
    u64 construct(u64 lpar, u64 id, u64 port, u64 flags, u64 out_size, u64 in_size,
                  u64 out_outlet, u64 in_outlet, logical_console **out);
};
logical_console_table *get_logical_console_table();

struct console_port {
    char pad0[0x39];
    bool m_ready;
};
console_port *hypervisor_console_port();

class segment_lock {
public:
    spin_lock *m_lock;
    u32 m_msr;

    static void take(spin_lock *l, u32 msr)
    {
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    segment_lock(spin_lock *l) : m_lock(l)
    {
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
        take(l, msr);
    }
    ~segment_lock() { release(); }
    void release()
    {
        __asm__ volatile("lwsync" ::: "memory");
        m_lock->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr) : "memory");
    }
    void acquire() { take(m_lock, m_msr); }
};

static inline u64 card_order(u64 v)
{
    u64 r = 0;
    const char *s = (const char *)&v + 7;
    char *d = (char *)&r;
    for (int i = 0; i < 8; i++)
        *d++ = *s--;
    return r;
}

struct card_header {
    u64 code;
    u64 value;
};

static inline u64 pack_name(u64 a)
{
    u64 name = 0;
    char *d = (char *)&name + 7;
    const char *s = (const char *)&a;
    int i;
    for (i = 0; s[i] != 0 && i < 8; i++)
        *d-- = s[i];
    if (i != 7)
        *d = 0;
    return name;
}
static inline void card_put(char *buf, u64 code, u64 value)
{
    card_header *h = (card_header *)buf;
    h->code = card_order(code);
    h->value = card_order(value);
}

enum {
    CARD_READ = 1,
    CARD_WRITE = 2,
    CARD_DONE = 4,
    CARD_NAME = 5,
    CARD_SET = 6,
    CARD_CHUNK_SENT = 7,
    CARD_CHUNK_TAKEN = 8,
    CARD_VALUE = 9,
    CARD_ADDRESS = 10,
    CARD_VALUE2 = 12,
    CARD_RECEIVE = 13,
    CARD_END = 15,
};

extern u64 g_console_packet_size;

extern char g_dbgcard_link_class[];
extern u64 g_hypervisor_console;

class dbgcard_link : public typed_object {
public:
    strong_ref<logical_console> m_ctl;
    strong_ref<logical_console> m_data;
    u64 m_busy;
    u64 m_lpar;
    int m_state;

    dbgcard_link(u64 lpar);
    virtual ~dbgcard_link();

    int status(u64 code);
    int receive_raw(logical_console *c, u64 dst, u64 n);
    int receive_to(u64 addr, u64 len, bool real, bool *bad);
    int send_raw(logical_console *c, const void *src, u64 n);
    int send_from(u64 addr, u64 len, bool real, bool *bad);
    bool send_target(u64 a, u64 b, bool two, bool real);
    int set(u64 a, u64 b, bool two, u64 v, bool real);
    int get(u64 a, u64 b, bool two, u64 what, u64 *v, bool real);
    int transfer_out(u64 a, u64 b, bool two, u64 offset, u64 buf, u64 size, u64 *done,
                     bool real);
    int receive(u64 what, u64 dst, u64 size);
    int transfer_in(u64 a, u64 b, bool two, u64 offset, u64 buf, u64 size, u64 *done,
                    bool real);

    bool try_busy()
    {
        u64 old;
        __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                         : "=&r"(old) : "r"(&m_busy), "r"(0UL), "r"(1UL) : "cr0", "memory");
        return old == 0;
    }
};

__attribute__((used)) inline int dbgcard_link::status(u64 code)
{
    switch (code) {
    case 1:
        return 0;
    case 2:
        return -6;
    case 3:
    case 4:
    case 5:
        return -5;
    case 6:
    case 7:
        return -9;
    default:
        return -13;
    }
}

class link_node : public auto_release_object {
public:
    strong_ref<link_node> m_next;
    strong_ref<link_node> m_prev;
    strong_ref<dbgcard_link> m_link;

    link_node() : m_next(this), m_prev(this), m_link(0) { }
    link_node(strong_ref<dbgcard_link> l) : m_next(this), m_prev(this), m_link(l) { }
    virtual ~link_node();

    dbgcard_link *find(u64 lpar);
    bool remove(u64 lpar);
    bool insert(strong_ref<dbgcard_link> l);
};

class dbgcard_links {
public:
    rw_spin_lock m_lock;
    strong_ref<link_node> *m_head;

    dbgcard_links();
    bool remove(u64 lpar);
    dbgcard_link *find(u64 lpar);
};
static dbgcard_links *g_dbgcard_links;

void dbgcard_partition_event(lpar *p, int event);

void register_dbgcard_callback()
{
    new (sizeof(partition_function))
        partition_callback_node(&g_partition_callbacks, (partition_function *)0, dbgcard_partition_event);
}

int lpar_range_to_real(u64 lpar_addr, u64 size, u64 *real0, u64 *len0, u64 *real1)
{
    if (lpar_addr > 0x3FFFFFFFFFFFFFFFUL)
        return -17;
    memory_region *s = (memory_region *)segments_of(t_partition)->get_containing(lpar_addr, false);
    if (s == 0)
        return -6;
    int r;
    {
        segment_lock g(&s->m_lock);
        while (s->m_done < s->m_end) {
            g.release();
            s->settle(s->m_end);
            g.acquire();
        }
        r = -6;
        if (s->accessible(t_partition)) {
            u64 off = lpar_addr - s->m_key;
            u64 last = off + size - 1;
            if (!s->rights(t_partition, off) || !s->rights(t_partition, last)
                || s->m_size <= last)
                r = -5;
            else if ((off ^ last) >> 12 != 0) {
                r = s->real_address(t_partition, off, real0);
                if (r == 0) {
                    u64 first = (~off & 0xfff) + 1;
                    *len0 = first;
                    r = s->real_address(t_partition, off + first, real1);
                }
            } else {
                r = s->real_address(t_partition, off, real0);
                *len0 = size;
            }
        }
    }
    return r;
}

__attribute__((used)) inline dbgcard_link *link_node::find(u64 lpar)
{
    if (m_link == 0)
        return 0;
    if (m_link->m_lpar == lpar)
        return m_link;
    return m_next->find(lpar);
}

dbgcard_link::dbgcard_link(u64 lpar)
    : typed_object(g_dbgcard_link_class), m_ctl(0), m_data(0)
{
    m_lpar = lpar;
    m_busy = 0;
    m_state = 0;
    logical_console *c;
    int rc = get_logical_console_table()->construct(m_lpar, 0xFFFE, g_hypervisor_console, 0,
                                                    0x20, 0x20, 0, 0, &c);
    if (rc != 0)
        return;
    m_ctl = c;
    rc = get_logical_console_table()->construct(m_lpar, 0xFFFF, g_hypervisor_console, 0,
                                                0xFF0, 0xFF0, 0, 0, &c);
    if (rc != 0)
        return;
    m_data = c;
}

dbgcard_link::~dbgcard_link()
{
    if (m_ctl != 0) {
        get_logical_console_table()->destroy(m_lpar, m_ctl->m_id);
        m_ctl = 0;
    }
    if (m_data != 0) {
        get_logical_console_table()->destroy(m_lpar, m_data->m_id);
        m_data = 0;
    }
}

int dbgcard_link::receive_raw(logical_console *c, u64 dst, u64 n)
{
    u64 done = 0;
    time_sec();
    platform_mode_zero(loader_params());
    while (n != 0) {
        c->read(n, (void *)dst, &done);
        if (done != n)
            c->flush();
        n -= done;
        dst += done;
    }
    return 0;
}

int dbgcard_link::receive_to(u64 addr, u64 len, bool real, bool *bad)
{
    u64 real0 = 0, len0 = 0, real1 = 0;
    int r = 0;
    if (real) {
        u64 mem = memory_size(loader_params());
        if (addr <= mem && len <= mem && addr + len <= mem)
            r = receive_raw(m_data, addr, len);
        else
            *bad = true;
    } else if (lpar_range_to_real(addr, len, &real0, &len0, &real1) == 0) {
        u64 n0 = len0;
        r = receive_raw(m_data, real0, len0);
        if (r == 0)
            r = receive_raw(m_data, real1, len - n0);
    } else {
        *bad = true;
    }
    return r;
}

int dbgcard_link::send_raw(logical_console *c, const void *src, u64 n)
{
    u64 done = 0;
    time_sec();
    platform_mode_zero(loader_params());
    while (n != 0) {
        c->write(n, src, &done);
        if (done != n)
            c->transmit_all();
        n -= done;
        src = (const char *)src + done;
    }
    c->transmit_all();
    return 0;
}

int dbgcard_link::send_from(u64 addr, u64 len, bool real, bool *bad)
{
    u64 real0 = 0, len0 = 0, real1 = 0;
    *bad = false;
    if (real) {
        u64 mem = memory_size(loader_params());
        if (addr <= mem && len <= addr && addr + len <= mem) {
            send_raw(m_data, (const void *)addr, len);
            return 0;
        }
        *bad = true;
        return 0;
    }
    if (lpar_range_to_real(addr, len, &real0, &len0, &real1) != 0) {
        *bad = true;
        return 0;
    }
    u64 n0 = len0;
    send_raw(m_data, (const void *)real0, len0);
    send_raw(m_data, (const void *)real1, len - n0);
    return 0;
}

bool dbgcard_link::send_target(u64 a, u64 b, bool two, bool real)
{
    char h[sizeof(card_header)];
    if (!two) {
        card_put(h, CARD_NAME, pack_name(a));
    } else {
        u64 n = b > 0x400 ? 0x400 : b;
        bool bad = false;
        send_from(a, n, real, &bad);
        if (bad)
            return false;
        card_put(h, CARD_ADDRESS, n);
    }
    send_raw(m_ctl, h, sizeof h);
    return true;
}

int dbgcard_link::set(u64 a, u64 b, bool two, u64 v, bool real)
{
    console_port *port = hypervisor_console_port();
    if (port == 0 || !port->m_ready)
        return -20;
    if (!try_busy())
        return -9;
    if (!send_target(a, b, two, real)) {
        m_busy = 0;
        return -5;
    }
    char h[sizeof(card_header)];
    card_put(h, CARD_SET, v);
    send_raw(m_ctl, h, sizeof h);
    card_put(h, CARD_END, 0);
    send_raw(m_ctl, h, sizeof h);
    int r = receive_raw(m_ctl, (u64)h, sizeof h);
    if (r != 0) {
        m_busy = 0;
        return r;
    }
    card_order(((card_header *)h)->code);
    u64 value = card_order(((card_header *)h)->value);
    m_busy = 0;
    return status(value);
}

static inline void send_zeros(logical_console *c, u64 n)
{
    char zero = 0;
    u64 done = 0;
    time_sec();
    platform_mode_zero(loader_params());
    for (; n != 0; n--) {
        c->write(1, &zero, &done);
        if (done != 1)
            c->transmit_all();
    }
    c->transmit_all();
}

static inline void skip_bytes(logical_console *c, u64 n)
{
    u64 done = 0;
    char byte = 0;
    time_sec();
    platform_mode_zero(loader_params());
    for (; n != 0; n--) {
        c->read(1, &byte, &done);
        if (done != 1)
            c->flush();
    }
}

int dbgcard_link::get(u64 a, u64 b, bool two, u64 what, u64 *v, bool real)
{
    *v = 0;
    console_port *port = hypervisor_console_port();
    if (port == 0 || !port->m_ready)
        return -20;
    if (!try_busy())
        return -9;
    if (!send_target(a, b, two, real)) {
        m_busy = 0;
        return -5;
    }
    card_header h;
    h.code = card_order(what);
    h.value = card_order(0x7FFFFFFF);
    send_raw(m_ctl, &h, sizeof h);
    int r = receive_raw(m_ctl, (u64)&h, sizeof h);
    if (r != 0) {
        m_busy = 0;
        return r;
    }
    u64 code = card_order(h.code);
    u64 value = card_order(h.value);
    if (code == CARD_VALUE || code == CARD_VALUE2) {
        *v = value;
        receive_raw(m_ctl, (u64)&h, sizeof h);
        code = card_order(h.code);
        value = card_order(h.value);
    }
    m_busy = 0;
    return status(value);
}

int dbgcard_link::transfer_out(u64 a, u64 b, bool two, u64 offset, u64 buf, u64 size,
                               u64 *done, bool real)
{
    console_port *port = hypervisor_console_port();
    if (port == 0 || !port->m_ready)
        return -20;
    *done = 0;
    if (!try_busy())
        return -9;
    if (!send_target(a, b, two, real)) {
        m_busy = 0;
        return -5;
    }
    card_header h;
    h.code = card_order(CARD_SET);
    h.value = card_order(offset);
    send_raw(m_ctl, &h, sizeof h);
    h.code = card_order(CARD_WRITE);
    h.value = card_order(size);
    send_raw(m_ctl, &h, sizeof h);
    bool missing = false;
    while (size != 0) {
        u64 n = g_console_packet_size - 16;
        if (n > size)
            n = size;
        bool bad = false;
        send_from(buf, n, real, &bad);
        if (bad) {
            send_zeros(m_data, n);
            missing = true;
        }
        *done += n;
        h.code = card_order(CARD_CHUNK_SENT);
        h.value = card_order(n);
        send_raw(m_ctl, &h, sizeof h);
        int r = receive_raw(m_ctl, (u64)&h, sizeof h);
        if (r != 0) {
            m_busy = 0;
            return r;
        }
        card_order(h.code);
        card_order(h.value);
        size -= n;
        buf += n;
    }
    h.code = card_order(CARD_DONE);
    h.value = card_order(1);
    send_raw(m_ctl, &h, sizeof h);
    int r = receive_raw(m_ctl, (u64)&h, sizeof h);
    if (r != 0) {
        m_busy = 0;
        return r;
    }
    card_order(h.code);
    u64 value = card_order(h.value);
    m_busy = 0;
    if (missing)
        return -5;
    return status(value);
}

int dbgcard_link::receive(u64 what, u64 dst, u64 size)
{
    console_port *port = hypervisor_console_port();
    if (port == 0 || !port->m_ready)
        return -20;
    if (!try_busy())
        return -9;
    card_header h;
    h.code = card_order(CARD_RECEIVE);
    h.value = card_order(what);
    send_raw(m_ctl, &h, sizeof h);
    bool missing = false;
    for (;;) {
        int r = receive_raw(m_ctl, (u64)&h, sizeof h);
        if (r != 0) {
            m_busy = 0;
            return r;
        }
        u64 code = card_order(h.code);
        u64 value = card_order(h.value);
        if (code == CARD_DONE) {
            m_busy = 0;
            if (missing)
                return -5;
            return status(value);
        }
        if (value <= size) {
            r = receive_raw(m_data, dst, value);
            if (r != 0) {
                m_busy = 0;
                return r;
            }
        } else {
            skip_bytes(m_data, value);
            missing = true;
        }
        h.code = card_order(CARD_CHUNK_TAKEN);
        h.value = card_order(value);
        send_raw(m_ctl, &h, sizeof h);
    }
}

int dbgcard_link::transfer_in(u64 a, u64 b, bool two, u64 offset, u64 buf, u64 size,
                              u64 *done, bool real)
{
    console_port *port = hypervisor_console_port();
    if (port == 0 || !port->m_ready)
        return -20;
    *done = 0;
    if (!try_busy())
        return -9;
    if (!send_target(a, b, two, real)) {
        m_busy = 0;
        return -5;
    }
    card_header h;
    h.code = card_order(CARD_SET);
    h.value = card_order(offset);
    send_raw(m_ctl, &h, sizeof h);
    h.code = card_order(CARD_READ);
    h.value = card_order(size);
    send_raw(m_ctl, &h, sizeof h);
    bool missing = false;
    for (;;) {
        int r = receive_raw(m_ctl, (u64)&h, sizeof h);
        if (r != 0) {
            m_busy = 0;
            return r;
        }
        u64 code = card_order(h.code);
        u64 value = card_order(h.value);
        if (code == CARD_DONE || size == 0) {
            m_busy = 0;
            if (missing)
                return -5;
            return status(value);
        }
        bool bad = false;
        r = receive_to(buf, value, real, &bad);
        if (bad) {
            skip_bytes(m_data, value);
            missing = true;
        }
        if (r != 0) {
            m_busy = 0;
            return r;
        }
        *done += value;
        h.code = card_order(CARD_CHUNK_TAKEN);
        h.value = card_order(value);
        size -= value;
        buf += value;
        send_raw(m_ctl, &h, sizeof h);
    }
}

bool link_node::remove(u64 lpar)
{
    if (m_link == 0)
        return false;
    if (m_link->m_lpar != lpar)
        return m_next->remove(lpar);
    m_next->m_prev = m_prev;
    m_prev->m_next = m_next;
    m_prev = 0;
    m_next = 0;
    return true;
}

bool dbgcard_links::remove(u64 lpar)
{
    if (lpar == 1)
        return false;
    rw_spin_lock::writer_lock w(&m_lock);
    strong_ref<link_node> first;
    first = (*m_head)->m_next;
    return first->remove(lpar);
}

void dbgcard_partition_event(lpar *p, int event)
{
    if (__builtin_expect(event == 3, 0))
        g_dbgcard_links->remove(p->m_entry.m_id);
}

dbgcard_links::dbgcard_links() : m_head(0)
{
    m_head = (strong_ref<link_node> *)std::malloc(sizeof(strong_ref<link_node>));
    new (m_head) strong_ref<link_node>(0);
    *m_head = new (std::nothrow) link_node();
}

link_node::~link_node()
{
    m_next = 0;
    m_prev = 0;
    m_link = 0;
}

int dbgcard_links_init()
{
    return (g_dbgcard_links = new (std::nothrow) dbgcard_links()) != 0 ? 1 : 0;
}

bool link_node::insert(strong_ref<dbgcard_link> l)
{
    strong_ref<link_node> n;
    n = new (std::nothrow) link_node(l);
    if (n == 0)
        return false;
    m_next->m_prev = n;
    n->m_next = m_next;
    n->m_prev = this;
    m_next = n;
    return true;
}

dbgcard_link *dbgcard_links::find(u64 lpar)
{
    rw_spin_lock::writer_lock w(&m_lock);
    strong_ref<link_node> first;
    first = (*m_head)->m_next;
    dbgcard_link *l = first->find(lpar);
    if (l == 0) {
        strong_ref<dbgcard_link> made;
        made = new (std::nothrow) dbgcard_link(lpar);
        if (made != 0) {
            if (made->m_data == 0 || made->m_ctl == 0)
                delete made.get();
            else if (!(*m_head)->insert(made))
                delete made.get();
            else
                l = made;
        }
    }
    return l;
}

dbgcard_link *find_dbgcard_link(u64 lpar)
{
    return g_dbgcard_links->find(lpar);
}
