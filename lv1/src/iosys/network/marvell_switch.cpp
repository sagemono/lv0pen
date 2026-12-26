typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#include "spin_lock.h"
#include "io_allocater.h"

struct gelic_window_view {
    char pad0[0x30];
    u64 m_ea;
};
extern gelic_window_view *g_gelic_device;

class net_controller {
public:
    void set_link(u64 mode);
};
extern net_controller *g_net_controller;

class gelic_timer_owner {
public:
    virtual ~gelic_timer_owner() { }
    virtual void fire() = 0;
    u64 m_delay;
};

class gelic_irq {
public:
    char pad0[0x60];
    bool m_link_changed;

    int start_timer(gelic_timer_owner *t);
};
extern gelic_irq *g_gelic_irq;

void gelic_phy_write(u32 value, u32 delay);

struct phy_net_view {
    char pad0[0x18];
    bool m_wireless;
};
extern phy_net_view *g_phy_net __asm__("g_net_state");

#define MDIO_READ_CMD(reg)      (0x200000 | (reg) << 16)
#define MDIO_WRITE_CMD(reg, v)  (0x200000 | (reg) << 16 | (v))

#define MDIO_READ_RAW(cmd, v) \
    do { \
        volatile u32 *r_ = (volatile u32 *)((g_gelic_device->m_ea + 0x70) | 0x8000000000000000UL); \
        *r_ = (cmd); \
        for (int n_ = 1000; n_ != 0; n_--) \
            if ((int)*r_ >= 0) { \
                (v) = *r_; \
                break; \
            } \
    } while (0)
#define MDIO_READ(reg, v) MDIO_READ_RAW(MDIO_READ_CMD(reg), v)

static inline void mdio_write(u32 cmd)
{
    u64 base = g_gelic_device->m_ea;
    volatile u32 *st = (volatile u32 *)(base | 0x8000000000000000UL);
    *(volatile u32 *)((base + 0x6C) | 0x8000000000000000UL) = cmd;
    for (int n = 1000; n != 0; n--)
        if (*st & 0x80) {
            *st = 0x80;
            break;
        }
}

class gelic_phy {
public:
    u32 m_id;

    gelic_phy() : m_id(0) { }
    virtual ~gelic_phy() { }
    virtual void reset() = 0;
    virtual void update(u32 port, u64 unused, u16 status) = 0;
    virtual long setup() = 0;
    virtual u32 port_count() = 0;
    virtual int get_speed(u32 port, int *speed) = 0;
    virtual bool link_up(u32 port) = 0;
    virtual bool full_duplex(u32 port) = 0;
    virtual int set_mode(u32 port, u64 mode) = 0;
    virtual void restart(u32 port) = 0;
};

#define SMI(addr, reg)          ((addr) << 21 | (reg) << 16)
#define SW_GLOBAL               27

static u32 g_switch_port;
static u16 g_switch_bmcr;

class marvell_switch : public gelic_phy, public gelic_timer_owner {
public:
    struct port {
        bool m_link;
        bool m_full_duplex;
        int m_speed;
    };

    u16 m_switch_id;
    u32 m_state;
    volatile port m_ports[4];

    marvell_switch();
    ~marvell_switch() { }

    int get_speed(u32 p, int *speed)
    {
        *speed = m_ports[p].m_speed;
        return 0;
    }
    u32 port_count() { return 4; }
    bool link_up(u32 p) { return m_ports[p].m_link; }
    bool full_duplex(u32 p) { return m_ports[p].m_full_duplex; }
    void restart(u32 p)
    {
        m_ports[p].m_link = false;
        m_ports[p].m_full_duplex = false;
        m_ports[p].m_speed = 0;
    }
    virtual void fire() { reset(); }

    void update(u32 port, u64 cause, u16 status);
    void reset();
    long setup();
    int set_mode(u32 port, u64 mode);
    void reset_port(u32 port);

    static const u64 k_settle = 210;
};

static inline void ppu_disable()
{
    u32 v = 0;
    MDIO_READ_RAW(SMI(SW_GLOBAL, 0), v);
    if ((v & 0xC000) != 0x8000) {
        MDIO_READ_RAW(SMI(SW_GLOBAL, 4), v);
        mdio_write((v & 0xBFFF) | SMI(SW_GLOBAL, 4));
    }
}

static inline void ppu_enable()
{
    u32 v = 0;
    MDIO_READ_RAW(SMI(SW_GLOBAL, 0), v);
    if ((v & 0xC000) == 0x4000)
        return;
    MDIO_READ_RAW(SMI(SW_GLOBAL, 4), v);
    mdio_write((u16)v | SMI(SW_GLOBAL, 4) | 0x4000);
}

void marvell_switch::update(u32 p, u64 cause, u16 status)
{
    if (p > 3)
        return;
    u16 c = cause;
    if (c & 0xC00) {
        if (status & 0x400)
            m_ports[p].m_link = true;
        else
            m_ports[p].m_link = false;
        if (link_up(p)) {
            if (m_ports[p].m_link) {
                if (status & 0x2000)
                    m_ports[p].m_full_duplex = true;
                else
                    m_ports[p].m_full_duplex = false;
            }
            if (m_ports[p].m_link) {
                if (status & 0x8000)
                    m_ports[p].m_speed = 1000;
                else if (status & 0x4000)
                    m_ports[p].m_speed = 100;
                else
                    m_ports[p].m_speed = 10;
            }
        } else {
            m_ports[p].m_full_duplex = false;
            m_ports[p].m_speed = 0;
        }
    } else {
        if ((c & 0x2000) && m_ports[p].m_link) {
            if (status & 0x2000)
                m_ports[p].m_full_duplex = true;
            else
                m_ports[p].m_full_duplex = false;
        }
        if ((c & 0x4000) && m_ports[p].m_link) {
            if (status & 0x8000)
                m_ports[p].m_speed = 1000;
            else if (status & 0x4000)
                m_ports[p].m_speed = 100;
            else
                m_ports[p].m_speed = 10;
        }
    }
    g_gelic_irq->m_link_changed = true;
}

marvell_switch::marvell_switch()
{
    m_ports[0].m_link = false;
    m_ports[0].m_full_duplex = false;
    m_ports[0].m_speed = 0;
    m_ports[1].m_link = false;
    m_state = 0;
    m_ports[1].m_full_duplex = false;
    m_ports[1].m_speed = 0;
    m_ports[2].m_link = false;
    m_ports[2].m_full_duplex = false;
    m_ports[2].m_speed = 0;
    m_ports[3].m_link = false;
    m_ports[3].m_full_duplex = false;
    m_ports[3].m_speed = 0;
}

void marvell_switch::reset_port(u32 p)
{
    u32 a = p << 21;
    u32 v = 0;
    MDIO_READ_RAW(a | 0x100000, v);
    v = (u16)v | 0x800;
    mdio_write(a | 0x100000 | v);
    mdio_write(a | 0x9000);
    mdio_write(a | 0x120400);
}

void marvell_switch::reset()
{
    if (g_phy_net->m_wireless)
        return;
    u32 state = m_state;
    if (state == 0) {
        m_state = 2;
        ppu_disable();
        m_delay = k_settle;
        g_gelic_irq->start_timer(this);
        return;
    }
    if (state == 1) {
        set_mode(0, 0);
    } else if (state == 2) {
        u32 cause = 0;
        MDIO_READ_RAW(SMI(2, 0x13), cause);
        if ((u16)cause != 0) {
            u32 st = 0;
            MDIO_READ_RAW(SMI(2, 0x11), st);
            update(2, (u16)cause, st);
        }
    }
    m_state = 0;
    ppu_enable();
}

int marvell_switch::set_mode(u32 p, u64 mode)
{
    u32 state = m_state;
    if (state == 2)
        return -9;
    if (state == 0) {
        g_switch_bmcr = 0;
        g_switch_port = p;
        switch (mode) {
        case 4:
            g_switch_bmcr = 0x1000;
            break;
        case 0x10:
            g_switch_bmcr = 0;
            break;
        case 0x12:
            g_switch_bmcr = 0x100;
            break;
        case 0x20:
            g_switch_bmcr = 0x2000;
            break;
        case 0x22:
            g_switch_bmcr = 0x2100;
            break;
        case 0x40:
            g_switch_bmcr = 0x40;
            break;
        case 0x42:
            g_switch_bmcr = 0x140;
            break;
        default:
            return -17;
        }
        m_state = 1;
        ppu_disable();
        m_delay = k_settle;
        g_gelic_irq->start_timer(this);
        return 0;
    }
    if (state == 1) {
        u32 a = (u8)g_switch_port << 21;
        mdio_write(a);
        mdio_write(a | g_switch_bmcr);
        mdio_write(a | g_switch_bmcr | 0x8000);
    }
    return 0;
}

long marvell_switch::setup()
{
    if (g_phy_net->m_wireless)
        return 0;
    gelic_phy_write(16, 2);
    ppu_disable();
    iosys_udelay(k_settle);
    MDIO_READ_RAW(SMI(16, 3), m_switch_id);
    u32 hi = 0, lo = 0;
    MDIO_READ_RAW(SMI(2, 2), hi);
    MDIO_READ_RAW(SMI(2, 3), lo);
    m_id = hi << 16 | (u16)lo;
    u32 st = 0;
    MDIO_READ_RAW(SMI(2, 0x11), st);
    if (st & 0x400)
        m_ports[2].m_link = true;
    else
        m_ports[2].m_link = false;
    if (link_up(2)) {
        if (m_ports[2].m_link) {
            if (st & 0x2000)
                m_ports[2].m_full_duplex = true;
            else
                m_ports[2].m_full_duplex = false;
        }
        if (m_ports[2].m_link) {
            if (st & 0x8000)
                m_ports[2].m_speed = 1000;
            else if (st & 0x4000)
                m_ports[2].m_speed = 100;
            else
                m_ports[2].m_speed = 10;
        }
    } else {
        m_ports[2].m_full_duplex = false;
        m_ports[2].m_speed = 0;
    }
    u32 v = 0;
    MDIO_READ_RAW(SMI(12, 0), v);
    mdio_write((u16)v | SMI(12, 0) | 0x800);
    mdio_write(SMI(18, 4) | 0x77);
    reset_port(2);
    v = 0;
    MDIO_READ_RAW(SMI(SW_GLOBAL, 4), v);
    mdio_write((u16)v | SMI(SW_GLOBAL, 4) | 2);
    ppu_enable();
    return 0;
}
