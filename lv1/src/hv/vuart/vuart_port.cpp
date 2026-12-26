#include "hvcall.h"
#include "event_port.h"
#include "io_irq.h"
#include "spin_lock.h"
#include "cellos_std.h"
#include "table.h"

typedef unsigned char u8;

#define VUART_NOT_CONNECTED         0x9FE5F901UL
#define VUART_PEER_BUSY             0x9FE5F902UL
#define VUART_SELF_CONNECT          0x9FE5F903UL
#define VUART_NO_SUCH_PORT          0x9FE5F904UL
#define VUART_DUPLICATE             0x9FE5F905UL
#define OBJECT_GOING                0x997997D2B58E3C01UL

class vuart_port;
class vuart_manager;

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

class port_listener {
public:
    virtual ~port_listener() { }
    virtual void changed(vuart_port *p) = 0;
};
typedef callback_node<port_listener> port_listener_node;

template <class T> class member_listener : public port_listener {
public:
    T *m_obj;
    void (T::*m_fn)(vuart_port *p);

    member_listener(T *obj, void (T::*fn)(vuart_port *)) : m_obj(obj), m_fn(fn) { }
    void changed(vuart_port *p) { (m_obj->*m_fn)(p); }
};

template <class T> class member_irq_callback : public irq_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *source, bool *unmask);

    member_irq_callback(T *obj, void (T::*fn)(void *, bool *)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *source, bool *unmask) { (m_obj->*m_fn)(source, unmask); }
};

template <class T> class member_partition_callback : public partition_callback {
public:
    T *m_obj;
    void (T::*m_fn)(lpar *p, int event);

    member_partition_callback(T *obj, void (T::*fn)(lpar *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(lpar *p, int event) { (m_obj->*m_fn)(p, event); }
};

spin_lock g_vuart_lock;

struct peer_ref : weak_ref {
    peer_ref() { owner = 0; }
    void set(auto_release_object *o)
    {
        if (owner != 0)
            owner->detach(this);
        if (o != 0)
            o->attach(this);
    }
    void clear()
    {
        if (owner != 0)
            owner->detach(this);
    }
};

class vuart_port : public auto_release_object {
public:
    lf_list m_listeners;
    peer_ref m_peer;
    spin_lock m_lock;
    char *m_in;
    char *m_out;
    char *m_buf;
    u64 m_size;
    u64 m_bytes;
    bool m_closed;
    bool m_disconnected;

    vuart_port(u64 *status, u64 size);
    virtual ~vuart_port();

    u64 close();
    u64 connect(vuart_port *other);
    u64 receive(const void *buf, u64 size, u64 *done);
    u64 write(const void *buf, u64 size, u64 *done);
    u64 read(void *buf, u64 size, u64 *done);

    vuart_port *peer() const { return (vuart_port *)m_peer.owner; }
    static bool alive(vuart_port *p) { return p != 0 && (p->m_count >> 2) != 0; }
    vuart_port *live_peer()
    {
        spin_lock::guard g(&g_vuart_lock);
        vuart_port *p = peer();
        if (__builtin_expect(p == 0, 0) || __builtin_expect((p->m_count >> 2) == 0, 0))
            p = 0;
        return p;
    }
    void notify()
    {
        u64 *prev = &m_listeners.m_head;
        u64 cur = *prev;
        while (cur != 0) {
            port_listener_node *n = (port_listener_node *)(cur & ~1UL);
            u64 next = n->m_next;
            if (next & 1) {
                next &= ~1UL;
                if (lf_list::compare_and_swap(prev, cur, next) != cur) {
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
};

class lpar_vuart_port;

template <class T> class plain_ref {
public:
    T *m_ptr;

    plain_ref() : m_ptr(0) { }
    ~plain_ref()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
    plain_ref &operator=(T *p)
    {
        if (p != 0)
            p->add_ref();
        T *old = m_ptr;
        m_ptr = p;
        if (old != 0)
            old->release();
        return *this;
    }
    T *get() const { return m_ptr; }
    T *operator->() const { return m_ptr; }
};

class vuart_manager {
public:
    lpar *m_partition;
    spin_lock m_lock;
    plain_ref<io_irq_outlet> m_outlet;
    plain_ref<class lpar_segment> m_segment;
    partition_callback_node *m_on_partition;
    irq_callback_node *m_on_eoi;
    u64 *m_bitmap;
    u64 m_pending[4];
    u64 m_own_bitmap[4];
    u64 m_free[4];
    ref<lpar_vuart_port> m_ports[256];
    int m_pending_count;

    vuart_manager(u64 &status, lpar *p);
    ~vuart_manager();
    u64 disconnect(int port);
    void on_eoi(void *source, bool *unmask);
    u64 configure_irq(lpar_object **outlet, u64 bitmap, class lpar_segment *s);
    u64 create_port(u64 size, int port, int *out);
    u64 deconfigure_irq();
    void shutdown();
    void on_partition_event(lpar *p, int event);
    void update(vuart_port *p);

    static u64 bit(int n) { return 1UL << (63 - n % 64); }
    void set_pending(int n)
    {
        u64 v = m_pending[n / 64];
        if ((v & bit(n)) != 0) {
            v &= ~bit(n);
            m_pending_count--;
            m_pending[n / 64] = v;
            m_bitmap[n / 64] = v;
        }
    }
};

class lpar_vuart_port : public vuart_port {
public:
    u64 m_tx_trigger;
    u64 m_rx_trigger;
    u64 m_interrupt_mask;
    vuart_manager *m_manager;
    int m_index;

    lpar_vuart_port(u64 *status, u64 size)
        : vuart_port(status, size), m_tx_trigger(0), m_rx_trigger(0), m_interrupt_mask(0),
          m_manager(0), m_index(-1) { }
    ~lpar_vuart_port() { m_manager = 0; }

    u64 interrupt_status();
    u64 add_listener(vuart_manager *obj, void (vuart_manager::*fn)(vuart_port *));
};

class lpar_segment : public auto_release_object {
public:
    char pad30[0x38 - 0x30];
    spin_lock m_lock;
    char pad3c[0x68 - 0x3c];
    long m_started;
    long m_finished;

    virtual void v2();
    virtual bool accessible(lpar *p);
    void wait_finished(long n);
    void add_user();
    void remove_user();
};

extern char g_vuart_outlet_owner[];

vuart_port::vuart_port(u64 *status, u64 size)
{
    m_in = 0;
    m_out = 0;
    m_buf = (char *)std::malloc(size);
    m_size = size;
    m_bytes = 0;
    m_closed = false;
    m_disconnected = false;
    if (__builtin_expect(*status == 0, 1) && __builtin_expect(m_buf == 0, 0))
        *status = 1;
    else
        m_in = m_out = m_buf;
}

vuart_port::~vuart_port()
{
    if (__builtin_expect(m_buf != 0, 1))
        std::free(m_buf);
    m_peer.clear();
}

u64 vuart_port::close()
{
    spin_lock::lock g(&m_lock);
    if (m_closed)
        return 7;
    m_closed = true;
    vuart_port *p;
    {
        spin_lock::lock gg(&g_vuart_lock);
        p = peer();
        bool live = alive(p);
        if (!live)
            p = 0;
        if (p != 0) {
            p->m_peer.clear();
            p->m_disconnected = true;
        }
        m_peer.clear();
        m_disconnected = true;
    }
    g.release();
    notify();
    if (p != 0)
        p->notify();
    return 0;
}

u64 vuart_port::connect(vuart_port *other)
{
    spin_lock::lock g(&m_lock);
    if (m_closed)
        return 7;
    {
        spin_lock::lock gg(&g_vuart_lock);
        if (alive(peer()))
            return VUART_PEER_BUSY;
        if (alive(other->peer()))
            return VUART_SELF_CONNECT;
        if (other->m_disconnected)
            return VUART_NO_SUCH_PORT;
        other->m_peer.set(this);
        m_peer.set(other);
    }
    g.release();
    notify();
    other->notify();
    return 0;
}

u64 vuart_port::receive(const void *buf, u64 size, u64 *done)
{
    char *base = m_buf;
    char *end = base + m_size;
    spin_lock::lock g(&m_lock);
    if (__builtin_expect(live_peer() == 0, 0))
        return 5;
    u64 room = m_size - m_bytes;
    char *in = m_in;
    u64 n = 0;
    for (u64 left = std::min(room, size); left != 0; ) {
        u64 run = end - in;
        u64 k = std::min(left, run);
        char *at = in;
        in += k;
        memcpy_stub(at, (const char *)buf + n, k);
        n += k;
        left -= k;
        if (in >= end)
            in = base;
    }
    if (n == 0 && __builtin_expect(live_peer() == 0, 0))
        return VUART_NOT_CONNECTED;
    m_in = in;
    m_bytes += n;
    g.release();
    if (n != 0)
        notify();
    *done = n;
    return 0;
}

u64 vuart_port::write(const void *buf, u64 size, u64 *done)
{
    vuart_port *p = live_peer();
    if (__builtin_expect(p == 0, 0) || __builtin_expect(p->receive(buf, size, done) != 0, 0)) {
        spin_lock::lock g(&m_lock);
        return m_closed ? 7 : VUART_NOT_CONNECTED;
    }
    if (*done != 0)
        notify();
    return 0;
}

u64 vuart_port::read(void *buf, u64 size, u64 *done)
{
    char *base = m_buf;
    char *end = base + m_size;
    spin_lock::lock g(&m_lock);
    if (m_closed)
        return 7;
    u64 bytes = m_bytes;
    char *out = m_out;
    u64 n = 0;
    for (u64 left = std::min(size, bytes); left != 0; ) {
        u64 run = end - out;
        u64 k = std::min(left, run);
        char *at = out;
        out += k;
        memcpy_stub((char *)buf + n, at, k);
        n += k;
        left -= k;
        if (out >= end)
            out = base;
    }
    if (n == 0 && __builtin_expect(live_peer() == 0, 0))
        return VUART_NOT_CONNECTED;
    m_out = out;
    m_bytes = bytes - n;
    g.release();
    if (n != 0) {
        notify();
        vuart_port *p = live_peer();
        if (p != 0)
            p->notify();
    }
    *done = n;
    return 0;
}

u64 lpar_vuart_port::interrupt_status()
{
    if (m_closed)
        return 0;
    vuart_port *p = live_peer();
    u64 s;
    if (p == 0)
        s = 4;
    else if (p->m_bytes > m_tx_trigger)
        s = 8;
    else
        s = 9;
    if (m_size - m_bytes <= m_rx_trigger)
        s |= 2;
    return s;
}

u64 vuart_manager::disconnect(int port)
{
    lpar_vuart_port *p;
    {
        spin_lock::lock g(&m_lock);
        p = m_ports[port].get();
        if (__builtin_expect(p == 0, 0))
            return 3;
        u64 b = bit(port);
        u64 f = m_free[port / 64];
        set_pending(port);
        m_free[port / 64] = b | f;
        auto_release_object **slot = (auto_release_object **)&m_ports[port];
        auto_release_object *old = *slot;
        *slot = 0;
        if (old != 0)
            old->release();
    }
    p->close();
    p->m_manager = 0;
    return 0;
}

u64 lpar_vuart_port::add_listener(vuart_manager *obj, void (vuart_manager::*fn)(vuart_port *))
{
    port_listener_node *n = new (sizeof(member_listener<vuart_manager>))
        port_listener_node(&m_listeners, (member_listener<vuart_manager> *)0, obj, fn);
    if (__builtin_expect(n == 0, 0))
        return 1;
    if (__builtin_expect(compare_and_swap((u64 *)&m_manager, 0, (u64)n) == 0, 1))
        return 0;
    m_listeners.remove(n);
    return 5;
}

void vuart_manager::on_eoi(void *source, bool *)
{
    spin_lock::lock g(&m_lock);
    if (m_pending_count > 0)
        io_irq_outlet_raise((io_irq_outlet *)source);
}

vuart_manager::vuart_manager(u64 &status, lpar *p)
    : m_partition(p), m_lock(), m_outlet(), m_segment(), m_on_partition(0), m_on_eoi(0),
      m_bitmap(m_own_bitmap), m_pending(), m_own_bitmap(), m_free(), m_ports(),
      m_pending_count(0)
{
    u64 (&pending)[4] = m_pending;
    u64 *own = m_own_bitmap;
    pending[0] = 0;
    pending[1] = 0;
    pending[2] = 0;
    pending[3] = 0;
    own[0] = 0;
    own[1] = 0;
    own[2] = 0;
    own[3] = 0;
    memset(m_free, -1, sizeof m_free);
    m_on_partition = new (sizeof(member_partition_callback<vuart_manager>))
        partition_callback_node((lf_list *)((char *)p + 0x80),
                                (member_partition_callback<vuart_manager> *)0, this,
                                &vuart_manager::on_partition_event);
    if (m_on_partition == 0 && __builtin_expect(status == 0, 1))
        status = 1;
}

static inline void *&object_slot(lpar *p, u64 id)
{
    return p->m_objects.at(id);
}

static inline void unlock(spin_lock::guard &g)
{
    __asm__ volatile("lwsync" ::: "memory");
    g.m_lock->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr) : "memory");
}

static inline void relock(spin_lock::guard &g)
{
retry:
    if (__builtin_expect(spin_lock::disable_and_swap(&g.m_lock->m_word) != 0, 0)) {
        __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr));
        __asm__ volatile("mr 1,1");
        while (__builtin_expect(g.m_lock->m_word != 0, 0))
            ;
        __asm__ volatile("mr 2,2");
        goto retry;
    }
}

u64 vuart_manager::configure_irq(lpar_object **outlet, u64 address, lpar_segment *s)
{
    u64 *bitmap = (u64 *)address;
    spin_lock::lock g(&m_lock);
    if (m_outlet.get() != 0)
        return 5;
    u64 status = 0;
    io_irq_outlet *o = new (std::nothrow) io_irq_outlet(&status, m_partition, g_vuart_outlet_owner);
    if (o == 0)
        return 1;
    if (status != 0)
        return status;
    m_on_eoi = new (sizeof(member_irq_callback<vuart_manager>))
        irq_callback_node(&o->m_on_eoi, (member_irq_callback<vuart_manager> *)0, this,
                          &vuart_manager::on_eoi);
    if (m_on_eoi == 0)
        return 1;
    if (s != 0) {
        spin_lock::guard sg(&s->m_lock);
        while (s->m_finished < s->m_started) {
            unlock(sg);
            s->wait_finished(s->m_started);
            relock(sg);
        }
        if (!s->accessible(m_partition))
            return OBJECT_GOING;
        s->add_user();
    }
    m_bitmap = bitmap;
    m_segment = s;
    m_outlet = o;
    *outlet = o;
    bitmap[0] = m_pending[0];
    bitmap[1] = m_pending[1];
    bitmap[2] = m_pending[2];
    bitmap[3] = m_pending[3];
    o->add_ref();
    auto_release_object *old = (auto_release_object *)swap_pointer(&object_slot(m_partition, o->m_entry.m_id), (void *)o);
    if (old != 0)
        old->release();
    if (m_pending_count > 0)
        io_irq_outlet_raise(o);
    return 0;
}

u64 vuart_manager::create_port(u64 size, int port, int *out)
{
    u64 status = 0;
    lpar_vuart_port *p = new (std::nothrow) lpar_vuart_port(&status, size);
    if (p == 0)
        return 1;
    if (status != 0)
        return status;
    spin_lock::lock g(&m_lock);
    long n;
    if (port == -1) {
        int w;
        for (w = 0; w < 4; w++)
            if (m_free[w] != 0)
                break;
        if (w == 4)
            return VUART_DUPLICATE;
        n = w * 64 + cntlzd(m_free[w]);
    } else {
        if ((m_free[port / 64] & bit(port)) == 0)
            return 4;
        n = port;
    }
    m_ports[n] = p;
    m_free[n / 64] &= ~bit(n);
    int prev;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpwi %0,-1\n\tbne- 2f\n\tstwcx. %2,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(prev) : "r"(&p->m_index), "r"(n) : "cr0", "memory");
    p->add_listener(this, &vuart_manager::update);
    if (out != 0)
        *out = n;
    return 0;
}

u64 vuart_manager::deconfigure_irq()
{
    spin_lock::lock g(&m_lock);
    io_irq_outlet *o = m_outlet.get();
    if (o == 0)
        return 5;
    o->m_on_eoi.remove(m_on_eoi);
    auto_release_object *old = (auto_release_object *)swap_pointer(&object_slot(m_partition, o->m_entry.m_id), (void *)0);
    if (old != 0)
        old->release();
    m_bitmap = m_own_bitmap;
    m_segment->remove_user();
    m_segment = 0;
    m_outlet = 0;
    m_on_eoi = 0;
    return 0;
}

void vuart_manager::shutdown()
{
    for (int i = 0; i != 256; i++)
        disconnect(i);
    spin_lock::lock g(&m_lock);
    io_irq_outlet *o = m_outlet.get();
    lpar *p = m_partition;
    irq_callback_node *eoi = m_on_eoi;
    if (__builtin_expect(m_on_partition != 0, 1)) {
        ((lf_list *)((char *)p + 0x80))->remove(m_on_partition);
        m_on_partition = 0;
    }
    if (__builtin_expect(eoi != 0, 1)) {
        o->m_on_eoi.remove(eoi);
        m_on_eoi = 0;
    }
    m_outlet = 0;
    if (m_segment.get() != 0) {
        m_segment->remove_user();
        m_segment = 0;
    }
}

void vuart_manager::on_partition_event(lpar *, int event)
{
    if (event == 3)
        shutdown();
}

vuart_manager::~vuart_manager()
{
    shutdown();
}

void vuart_manager::update(vuart_port *vp)
{
    lpar_vuart_port *p = (lpar_vuart_port *)vp;
    spin_lock::lock g(&m_lock);
    int n = p->m_index;
    if (p != m_ports[n].get())
        return;
    spin_lock::lock pg(&p->m_lock);
    if (!p->m_closed && (p->interrupt_status() & p->m_interrupt_mask) != 0) {
        u64 v = m_pending[n / 64];
        if ((v & bit(n)) == 0) {
            v |= bit(n);
            m_pending[n / 64] = v;
            m_bitmap[n / 64] = v;
            if (++m_pending_count == 1 && m_outlet.get() != 0)
                io_irq_outlet_raise(m_outlet.get());
        }
    } else
        set_pending(n);
}
