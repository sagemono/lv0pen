#ifndef LV1_GELIC_H
#define LV1_GELIC_H

#include "spin_lock.h"
#include "iosys_device.h"
#include "io_irq.h"
#include "cellos_std.h"
#include "net_port.h"

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

extern iosys_mapped_region *g_gelic_device;
extern iosys_mapped_region *g_gelic_device2;

static const u64 REAL_MODE = 0x8000000000000000UL;

static inline volatile u32 &gelic_reg(u64 off)
{
    return *(volatile u32 *)((g_gelic_device->m_ea + off) | REAL_MODE);
}

u64 gelic_mac_hash(u64 mac);
int gelic_write_and_wait(u64 off, u32 value, const u32 *expect, unsigned int n,
                         long delay);
int gelic_find_devices();

class gelic_dma_engine {
public:
    bool m_halted;

    gelic_dma_engine();
    ~gelic_dma_engine();

    bool stop()
    {
        gelic_reg(0xE04) &= ~0x80000000U;
        int i = 0;
        do {
            if ((gelic_reg(0xE0C) & 3) == 0) {
                iosys_udelay(5);
                if ((gelic_reg(0xE0C) & 3) == 0)
                    return true;
            }
            iosys_udelay(1);
        } while (__builtin_expect(i++ != 999, 1));
        return false;
    }
    void start(u32 bus_addr)
    {
        gelic_reg(0xE00) = bus_addr;
        gelic_reg(0xE04) |= 0x80000000;
    }
};

static inline u64 gelic_cntlzd(u64 v)
{
    u64 n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(v));
    return n;
}

static inline u64 gelic_compare_and_swap64(volatile u64 *p, u64 expected, u64 v)
{
    u64 old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
    return old;
}

class gelic_tx {
public:
    virtual ~gelic_tx() { }
};

class gelic_dma : public gelic_tx {
public:
    net_port *m_current;
    gelic_dma_engine m_engine;
    spin_lock m_lock;

    ~gelic_dma();
#ifdef GELIC_INIT
    gelic_dma(int *status);
#endif
    int start_tx_dma(net_port *s, u64 bus_addr, u64 flags);
    void tx_done();
    int stop_tx_dma(net_port *s);
};

static inline u32 gelic_compare_and_swap(volatile u32 *p, u32 expected, u32 v)
{
    u32 old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
    return old;
}

void gelic_set_mac_address(u64 port, u64 mac);
void gelic_disable_mac_address(u64 port);
void gelic_accept_all_multicast(u64 port, int both);
void gelic_reject_all_multicast(u64 port);
void gelic_accept_multicast(u64 port, u64 mac, int both);

class gelic_card {
public:
    u64 m_multicast[32];
    u64 m_port;
    net_port *m_owner;
    volatile u32 m_rx_running;
    bool m_all_multicast;
    bool m_broadcast;
    bool m_rx_irq;

    gelic_card(int *status, u64 port, net_port *owner);
    virtual ~gelic_card() { }
    void enable_rx_irq();
    void disable_rx_irq();
    void stop_rx_dma();
    int start_rx_dma(u64 bus_addr);
    int remove_multicast(u64 mac, u64 all);
    int add_multicast(u64 mac, u64 all);
};

class gelic_phy {
public:
    u32 m_id;

    virtual ~gelic_phy() { }
    virtual void reset() = 0;
    virtual void update(u32 port, u64 cause, u16 status) = 0;
    virtual long setup() = 0;
    virtual u32 port_count() = 0;
    virtual int get_speed(u32 port, int *speed) = 0;
    virtual bool link_up(u32 port) = 0;
    virtual bool full_duplex(u32 port) = 0;
    virtual int set_mode(u32 port, u64 mode) = 0;
    virtual void restart(u32 port) = 0;
};

class null_phy : public gelic_phy {
public:
    void reset() { }
    void update(u32, u64, u16) { }
    long setup() { return 0; }
    u32 port_count() { return 0; }
    int get_speed(u32, int *) { return 0; }
    bool link_up(u32) { return false; }
    bool full_duplex(u32) { return false; }
    int set_mode(u32, u64) { return -20; }
    void restart(u32) { }
    ~null_phy();
};

class net_controller {
public:
    char pad0[8];
    gelic_phy *m_phy;
    int m_mac_kind;
    char pad14[0x18 - 0x14];
    u64 m_mac;
    u64 m_wol_unicast[16];
    u64 m_wol_multicast[4];
    char padc0;
    bool m_wol_any_unicast;
    bool m_wol_any_multicast;

    void phy_update(u16 port, u16 status, u16 aux);
#if defined(GELIC_IRQ_UNIT) || defined(NET_CONTROLLER_UNIT)
    void phy_reset(u32 unused);
#else
    void phy_reset();
#endif
    int set_port_mode(u32 port, u64 mode);
    void set_link(u64 mode);
    int arm_wake_on_lan();
    int wol_control(u64 code, u64 arg, u64 op, u64 *v1, u64 *v2);
    int do_control(net_port *s, u64 code, u64 a, u64 b, u64 c,
                   u64 *v1, u64 *v2);
    int control(net_port *s, u64 code, u64 a, u64 b, u64 c,
                u64 *v1, u64 *v2);
    int read_mac();
#ifdef GELIC_INIT
    net_controller(int *status);
    int init_dma();
    int init_phy();
    int init();
#endif
};
extern net_controller *g_net_controller;

void gelic_phy_write(u32 value, u32 delay);
#ifdef NET_CONTROLLER_UNIT
int gelic_init_mac(net_controller *);
#else
int gelic_init_mac();
#endif

class gelic_timer_owner {
public:
    virtual ~gelic_timer_owner() { }
    virtual void fire() = 0;
    u64 m_delay;
};

template <class T> class gelic_method : public irq_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *source, bool *unmask);

    gelic_method(T *obj, void (T::*fn)(void *, bool *)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *source, bool *unmask) { (m_obj->*m_fn)(source, unmask); }
};

class gelic_irq_base {
public:
    virtual ~gelic_irq_base() { }
};

#ifdef GELIC_IRQ_UNIT
class ioif_irq;
#endif

class gelic_irq : public gelic_irq_base {
public:
    spin_lock m_lock;
    outlet_ref m_outlet;
    irq_callback_node *m_node;
    u64 m_pending;
    u64 m_events;
    u64 m_events1;
    bool m_raised;
#ifdef GELIC_IRQ_UNIT
    char pad49[0x50 - 0x49];
    ioif_irq *m_irq;
#else
    char pad49[0x58 - 0x49];
#endif
    u64 m_extra;
    bool m_link_changed;
    u32 m_mask0;
    u32 m_mask1;
    u32 m_mask2;
    bool m_holding;
    bool m_enabled;
    char pad72[0x78 - 0x72];
    net_port *m_port0;
    net_port *m_port1;
    gelic_timer_owner *volatile m_timer;
    u64 m_left;

    ~gelic_irq();
#ifdef GELIC_INIT
    gelic_irq(int *status);
#endif
    void handle(u32 st0, u32 st1, u32 st2);
#ifdef GELIC_IRQ_UNIT
    int disconnect_locked(u64 caller);
#else
    int disconnect_locked();
#endif
    int set_timer(gelic_timer_owner *t);
    int start_timer(gelic_timer_owner *t);
    void eoi(void *source, bool *unmask);
    void disable();
    int disconnect(net_port *port);
    int disconnect(u64 lpar, u64 id);
    int connect(u64 lpar, u64 id);
    void interrupt();

    io_irq_outlet *live_outlet()
    {
        auto_release_object *o = m_outlet.owner;
#ifdef GELIC_IRQ_UNIT
        if (__builtin_expect(o == 0, 0) || __builtin_expect(o->m_count >> 2 == 0, 0))
#else
        if (o == 0 || o->m_count >> 2 == 0)
#endif
            return 0;
        return (io_irq_outlet *)o;
    }
    void raise_port0(u64 events)
    {
        net_port *p = m_port0;
        if (p->m_state != 2 || p->m_status_indicator == (u64 *)-1)
            return;
        *p->m_status_indicator = events;
        if (p->m_irq_mask & events) {
            io_irq_outlet *o = live_outlet();
            if (o != 0) {
                m_raised = true;
                io_irq_outlet_raise(o);
            }
        }
    }
};

extern gelic_irq *g_gelic_irq;
extern gelic_dma *g_gelic_dma;

struct eurus_event {
    u8 bytes[64];
};
struct eurus_event_head {
    u32 kind;
    u32 value;
    u8 reserved[12];
    u16 port;
    u16 aux;
    u16 status;
} __attribute__((packed));
class eurus_ring {
public:
    volatile u32 *m_head;
    volatile u32 *m_tail;
    eurus_event *m_slots;
    u64 m_count;

    eurus_ring();
    int init(u32 *mem, u64 size);
    void reset();
    bool ready();
    int push(const u8 *frame);
    int pop(u8 *out);
};

struct eurus_buffer {
    u64 m_data;
    u64 m_cur;
    struct gelic_descriptor *m_descr;
};
class eurus_buffer_pool {
public:
    eurus_buffer *get_command_buffer();
    void put_buffer(eurus_buffer *b);
    eurus_buffer *get_event_buffer();
#ifdef GELIC_INIT
    eurus_buffer_pool(int *status);
#endif

    char m_pad[0x10];
    u64 m_memory;
    char m_pad18[0x28 - 0x18];
    u64 m_bus;
#ifdef EURUS_DEVICE_INIT
    char m_pad30[0x50 - 0x30];
#endif
};
extern eurus_buffer_pool *g_eurus_buffer_pool;

struct gelic_hw_descr {
    u32 buf_addr;
    u32 buf_size;
    u32 next;
    u32 status;
    u32 pad[3];
    u32 result;
};
struct gelic_descriptor {
    virtual ~gelic_descriptor();
    virtual void v2();
    virtual void v3();
    virtual void v4();
    virtual bool done();
    gelic_hw_descr *m_hw;
    eurus_buffer *m_buffer;
    u32 m_bus;
};

template <int K> class gelic_ring {
public:
    virtual ~gelic_ring() { std::free(m_slots); }
#ifdef GELIC_INIT
    gelic_ring(u64 last, u64 count, int *status)
        : m_last(last), m_count(count), m_head(0), m_tail(0), m_slots(0)
    {
        m_slots = (gelic_descriptor **)std::malloc(count * sizeof *m_slots);
        if (m_slots == 0) {
            *status = -9;
            return;
        }
        for (u64 i = 0; i < m_count; i++)
            m_slots[i] = 0;
        *status = 0;
    }
#endif
#ifdef GELIC_INIT
    u64 m_last;
#else
    char pad8[0x10 - 8];
#endif
    u64 m_count;
    u64 m_head;
    u64 m_tail;
    gelic_descriptor **m_slots;

    bool empty() { return m_tail == m_head; }
    gelic_descriptor *first() { return m_tail != m_head ? m_slots[*(volatile u64 *)&m_tail] : 0; }
    bool push(gelic_descriptor *d)
    {
        u64 n = m_count;
        if ((m_head + 1) % n == m_tail)
            return false;
        m_slots[m_head] = d;
        gelic_descriptor *prev = m_slots[(m_head + n - 1) % n];
        if (prev != 0)
            prev->m_hw->next = d->m_bus;
        m_head++;
        m_head %= n;
        return true;
    }
    void pop()
    {
        gelic_descriptor **s = m_slots;
        u64 n = m_count;
        s[m_tail]->m_hw->next = 0;
        s[m_tail++] = 0;
        m_tail %= n;
    }
};
typedef gelic_ring<0> gelic_rx_ring;
typedef gelic_ring<1> gelic_tx_ring;

class eurus_listener {
public:
    virtual ~eurus_listener() { }
    virtual void deliver(eurus_buffer *b) = 0;
};

class eurus_dma_base {
public:
    virtual ~eurus_dma_base() { }
};

class eurus_dma : public eurus_dma_base, public gelic_timer_owner {
public:
    u64 m_chip_mac;
    net_port *m_port;
    eurus_listener *m_listener;
    gelic_tx_ring *m_tx;
    gelic_rx_ring *m_rx;
    u64 m_events;
    bool m_filter;
    eurus_buffer *m_command;

    ~eurus_dma();
#ifdef GELIC_INIT
    eurus_dma(int *status);
#endif
    int add_rx_buffer();
    int start();
    int send(eurus_buffer *b, int mode);
    void fire();
    void receive();
    void interrupt();
};

void eurus_get_dst(eurus_buffer *b, u64 *mac);
void eurus_put_src(eurus_buffer *b, u64 mac);
void eurus_put_dst(eurus_buffer *b, u64 mac);

struct eurus_frame_view {
    u8 pad0[0x1c];
    u32 seq;
    u32 crc;
    u32 command;
    u32 arg[4];
} __attribute__((packed));

static inline u32 le32(u32 x)
{
    u32 r;
    __asm__("rotlwi %0,%1,8\n\trlwimi %0,%1,24,0,7\n\trlwimi %0,%1,24,16,23" : "=&r"(r) : "r"(x));
    return r;
}

class eurus_frame_builder {
public:
    eurus_buffer *m_buf;
    eurus_frame_view *m_frame;

    void start(eurus_buffer *b);
    eurus_frame_builder() { }
    eurus_frame_builder(eurus_buffer *b, u64 dst, u64 src);
    ~eurus_frame_builder();
    u64 finish(u32 command);
    int finish_config(u32 command);
};

class eurus_fw_base {
public:
    virtual ~eurus_fw_base() { }
};
class eurus_queue : public eurus_fw_base, public eurus_listener {
public:
    u32 m_state;
    u64 m_pos;
    u64 m_data;
    u64 m_size;
    u32 m_seq;
    u32 m_chunk;

    ~eurus_queue();
#ifdef GELIC_INIT
    eurus_queue(int *status);
#endif
    void send_chunk();
    void configure();
    void deliver(eurus_buffer *b);
    int load(u64 data, u64 size);
    void clear();
};
u64 eurus_dma_sync(void *dev, void *p, u64 n);

class eurus_base {
public:
    virtual ~eurus_base() { }
};

class eurus_device : public eurus_base {
public:
    io_irq_outlet *m_outlet;
    u64 m_size;
    u64 m_buffer;
    u64 m_state;
    u8 m_region;
    char pad29;
    u16 m_region_code;
    u32 m_version[3];
    u64 m_mac;
    u64 m_bssid;

    ~eurus_device();
#ifdef GELIC_INIT
    eurus_device(int *status);
#endif
    int send(u64 addr, u64 size, u64 flags);
    int connect(u64 id);
    int port_usable(u32 port);
    int start(u64 a, u64 b);
    int set_buffer(u64 addr, u64 size, u64 flags);
};
extern eurus_device *g_eurus;

class eurus_cmd_frame {
public:
    u8 *m_frame;

    eurus_cmd_frame(eurus_buffer *b);
    eurus_cmd_frame(eurus_buffer *b, u16 command, const u8 *data, u16 len);
    virtual ~eurus_cmd_frame() { }
};
extern bool g_eurus_vlan;
extern u16 g_eurus_cmd_seq;

class eurus_bss {
public:
    u8 *m_rec;
    bool m_ready;

    u64 length() const { return (u64)m_rec[0] << 8 | m_rec[1]; }
    u64 ie_length() const { return length() - 19; }
    u8 *ies() const { return m_rec + 21; }
    inline int find_ie(u8 id, u8 **p, u64 *n)
    {
        u64 len = ie_length();
        if (len == 0)
            return -17;
        u8 *ie = ies();
        u64 off = 0;
        for (;;) {
            u8 *e = ie + off;
            if (off + 2 > len)
                break;
            u64 next = (u32)(off + e[1] + 2);
            if (next > len)
                break;
            if (ie[off] == id) {
                *p = e;
                *n = e[1] + 2;
                return 0;
            }
            off = next;
        }
        return -6;
    }

#ifdef EURUS_BSS_EMIT
    __attribute__((used))
#endif
    void clear() { m_rec = 0; m_ready = false; }
#ifdef GELIC_INIT
    eurus_bss();
#endif
#ifdef EURUS_BSS_EMIT
    int copy_rates(const u8 *rates, u64 n, u8 *out);
#else
    void copy_rates(const u8 *rates, u64 n, u8 *out);
#endif
    void get_ies(u8 **p, u64 *n);
    int next_ie(u8 id, u8 **p, u64 *n, u64 *pos);
    void set(u8 *rec);
    int find_element(u8 id, u8 **p, u64 *n);
    bool has_54m();
    u32 security();
};

class eurus_request {
public:
    u32 m_step;
    eurus_buffer *m_buffer;
    u16 m_command;
    u8 *m_data;
    u64 m_a;
    u64 m_b;
    u64 m_r38;
    u64 m_r40;
    bool m_queued;

    eurus_request() : m_step(2), m_buffer(0), m_data(0), m_queued(false) { }
    virtual ~eurus_request() { }
    virtual int start() = 0;
    virtual int answer(eurus_cmd_frame *f) = 0;

    static void *operator new(unsigned long size, const struct eurus_nothrow &) throw();
    static void operator delete(void *p);

    int prepare(u16 command, u8 *data, u16 len);
    void build(u16 command, u8 *data, u16 len)
    {
        eurus_buffer *b = g_eurus_buffer_pool->get_command_buffer();
        m_buffer = b;
        if (b != 0) {
            eurus_cmd_frame f(b, command, data, len);
            m_command = command;
            m_data = data;
        }
    }
    void cmd_1103(u32 a, u32 b, u32 c);
    void cmd_112d();
    void cmd_1101(u32 a, u32 b);
    void cmd_1025(u8 a);
    void cmd_01ed(u64 a);
    void cmd_1123();
    void cmd_1129(u32 a, u32 b);
    void cmd_01fb();
    void cmd_110d();
    void cmd_1041(u64 bssid);
    void cmd_1031(u8 a);
    void cmd_110b(u32 a, u32 b);
    void cmd_1109(u8 kind, u32 a, u16 b, u16 c, u16 d);
    void cmd_1115_a(u32 a, bool b);
    void cmd_1115_b(u32 a, bool b);
    void cmd_1115_c(u32 a, bool b);
    void cmd_1115_d(u32 a, u32 b);
    void cmd_0029();
    void cmd_1121(u32 a, u32 b, u32 c);
    void cmd_111d(u32 a, u32 b);
};
struct eurus_nothrow { };
extern const eurus_nothrow g_eurus_nothrow;

class eurus_cmd_base {
public:
    virtual ~eurus_cmd_base() { }
};
struct eurus_slot {
    eurus_request *m_request;
    bool m_free;
};
class eurus_cmd : public eurus_listener, public eurus_cmd_base {
public:
    u64 m_buffer;
    u64 m_size;
    u64 m_state;
    eurus_ring *m_ring;
    spin_lock m_lock;
    eurus_request *m_current;
#ifdef EURUS_SLOTS_VOLATILE
    volatile eurus_slot m_slots[4];
#else
    eurus_slot m_slots[4];
#endif

    ~eurus_cmd();
#ifdef GELIC_INIT
    eurus_cmd(int *status);
#endif
    void *allocate();
    void release(void *p);
    int submit(eurus_request *r);
    void reset_ring();
    void clear();
    int set_ring(u64 mem, u64 size);
    int pop_event(u32 *kind, u32 *value, u64 *more);
    int init_ring(u32 *mem, u64 size);
    void on_answer(eurus_cmd_frame *f);
    int set_mode(u64 mode, u64 arg);
    int set_port(u32 port, u64 mode);
    int send(u16 command, const u8 *data, u16 len);
    int send_raw(u16 command, u16 len);
    void on_event(const u32 *e);
    void deliver(eurus_buffer *b);
};
extern eurus_cmd *g_eurus_cmd;

class eurus_station_base {
public:
    virtual ~eurus_station_base() { }
};
class eurus_station : public eurus_station_base {
public:
    u32 m_r08;
    spin_lock m_lock;
    u32 m_state;
    u8 *m_buf;
    u32 *m_ring_mem;
    u8 *m_scan;
    u64 m_tag;
    u64 m_command;
    u64 m_status;
    u64 m_bssid;
    u64 m_length;
    u64 m_current;
    bool m_up;
    bool m_wep_set;
    bool m_wpa_set;
    bool m_common_set;
    eurus_bss m_bss[16];

    ~eurus_station();
#ifdef GELIC_INIT
    eurus_station(int *status);
#endif
    int associate(u64 a, u64 b, u64 *tag);
    void on_answer(eurus_cmd_frame *f);
    void reset();
    void up();
    int get_status(u64 *mode, u64 *more);
    void down();
    void on_event(const u32 *e);
    int wep_result(u64 addr, u64 size, u64 *out);
    int scan_result(u64 addr, u64 size, u64 *out);
    int set_common(u64 addr, u64 size, u64 *tag);
    int start_scan(u64 addr, u64 size, u64 *tag);
    int wpa_result(u64 addr, u64 size, u64 *out);
    int set_wpa(u64 addr, u64 size, u64 *tag);
    int set_wep(u64 addr, u64 size, u64 *tag);
    int control(u64 op, u64 a, u64 b, u64 *tag);
    int get_result(u64 tag, u64 addr, u64 size, u64 *status, u64 *out);

    eurus_bss *bss(u32 i)
    {
        if (i > 15 || !m_bss[i].m_ready)
            return 0;
        return &m_bss[i];
    }
    int issue(u16 command, u16 len, u64 *tag)
    {
        u64 t = ++m_tag;
        if (t == 0) {
            t = 1;
            m_tag = 1;
        }
        *tag = t;
        m_state = 2;
        m_command = command;
        m_status = 0;
        return g_eurus_cmd->send(command, m_buf, len);
    }
};
extern eurus_station *g_eurus_scan;

extern eurus_dma *g_eurus_dma;
extern eurus_queue *g_eurus_queue;

#endif
