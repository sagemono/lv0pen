#define SPIN_LOCK_PLAIN_DTOR
#include "gelic.h"

class gelic_mii_phy : public gelic_phy {
public:
    spin_lock m_lock;
    volatile bool m_link;
    volatile bool m_full_duplex;
    volatile u32 m_speed;

    gelic_mii_phy();
    ~gelic_mii_phy() { }
    void reset();
    void update(u32 port, u64 status, u16 aux);
    long setup();
    u32 port_count() { return 3; }
    int get_speed(u32 port, int *speed);
    bool link_up(u32 port);
    bool full_duplex(u32 port);
    int set_mode(u32 port, u64 mode);
    void restart(u32 port);
};

static inline u32 mdio_read(u32 reg)
{
    gelic_reg(0x70) = (0x20 | reg) << 16;
    volatile u32 &r = gelic_reg(0x70);
    for (int i = 1000; i != 0; i--) {
        int v = r;
        if (v >= 0)
            return r;
    }
    return 0;
}

static inline u32 mdio_poll()
{
    for (int i = 1000; i != 0; i--) {
        int v = gelic_reg(0x70);
        if (v >= 0)
            return gelic_reg(0x70);
    }
    return 0;
}

static inline bool mdio_write(u32 reg, u32 value)
{
    gelic_reg(0x6C) = (0x20 | reg) << 16 | value;
    for (int i = 1000; i != 0; i--) {
        if (gelic_reg(0) & 0x80) {
            gelic_reg(0) = 0x80;
            return true;
        }
    }
    return false;
}

int gelic_mii_phy::get_speed(u32 port, int *speed)
{
    if (port == 2) {
        *speed = m_speed;
        return 0;
    }
    *speed = 0;
    return 0;
}

bool gelic_mii_phy::link_up(u32 port)
{
    if (port != 2)
        return false;
    return m_link;
}

bool gelic_mii_phy::full_duplex(u32 port)
{
    if (port != 2)
        return false;
    return m_full_duplex;
}

void gelic_mii_phy::update(u32, u64 status, u16 aux)
{
    if ((u32)status & 2) {
        if (aux & 4)
            m_link = true;
        else
            m_link = false;
    }
    if (link_up(2)) {
        switch (aux & 0x700) {
        case 0x100: m_speed = 10; m_full_duplex = false; break;
        case 0x200: m_speed = 10; m_full_duplex = true; break;
        case 0x300: m_speed = 100; m_full_duplex = false; break;
        case 0x500: m_speed = 100; m_full_duplex = true; break;
        case 0x600: m_speed = 1000; m_full_duplex = false; break;
        case 0x700: m_speed = 1000; m_full_duplex = true; break;
        default: m_speed = 0; m_full_duplex = false; break;
        }
    } else {
        m_link = false;
        m_full_duplex = false;
        m_speed = 0;
    }
}

void gelic_mii_phy::restart(u32)
{
    m_link = false;
    m_full_duplex = false;
    m_speed = 0;
}

void gelic_mii_phy::reset()
{
    spin_lock::lock g(&m_lock);
    u16 a = mdio_read(0x1A);
    u16 b = mdio_read(0x19);
    update(2, a, b);
    if (link_up(2)) {
        u64 mode;
        switch (m_speed) {
        case 100: mode = 32; break;
        case 1000: mode = 64; break;
        case 10: mode = 16; break;
        default: mode = 0; break;
        }
        if (m_full_duplex)
            mode |= 2;
        g_net_controller->set_link(mode);
    }
    g_gelic_irq->m_link_changed = true;
}

long gelic_mii_phy::setup()
{
    update(2, 14, (u16)mdio_read(0x19));
    u32 model = (m_id >> 4) & 0x3F;
    if (model == 10) {
        if (mdio_write(0x1C, 0xA410))
            mdio_write(0x1C, 0xB86A);
        else
            mdio_write(0x1C, 0xB86A);
    } else if (model == 22) {
        mdio_write(0x1C, 0xB460);
    }
    u32 v;
    volatile u32 &r = gelic_reg(0x70);
    r = 0x3B0000;
    for (int i = 1000;; ) {
        int x = r;
        if (x >= 0) {
            v = (r & 0xFFF1) | 0x3B0000;
            break;
        }
        if (--i == 0) {
            v = 0x3B0000;
            break;
        }
    }
    gelic_reg(0x6C) = v;
    for (int i = 1000; i != 0; i--) {
        if (gelic_reg(0) & 0x80) {
            gelic_reg(0) = 0x80;
            break;
        }
    }
    return 0;
}

gelic_mii_phy::gelic_mii_phy()
{
    m_id = 0;
    gelic_phy_write(16, 2);
    volatile u32 &r = gelic_reg(0x70);
    r = (0x20 | 2) << 16;
    u16 hi = mdio_poll();
    r = (0x20 | 3) << 16;
    u32 lo = mdio_poll();
    m_id = hi << 16 | (u16)lo;
}

int gelic_mii_phy::set_mode(u32, u64 mode)
{
    spin_lock::lock g(&m_lock);
    mdio_write(0, 0x8000);
    for (int i = 0;; i++) {
        if ((short)mdio_read(0) >= 0)
            break;
        iosys_udelay(1);
        if (i == 9) {
            gelic_phy_write(16, 2);
            break;
        }
    }
    setup();
    u32 adv;
    switch (mode) {
    case 0:
        mdio_write(0, 0x800);
        return 0;
    case 4:
        adv = (mdio_read(4) | 0x1E0) & 0xFFFF;
        mdio_write(4, adv);
        mdio_write(0, 0x1200);
        return 0;
    case 16:
        mdio_write(0, 0);
        return 0;
    case 18:
        mdio_write(0, 0x100);
        return 0;
    case 32:
        mdio_write(0, 0x2000);
        return 0;
    case 34:
        mdio_write(0, 0x2100);
        return 0;
    case 66:
        adv = mdio_read(4) & 0xFE1F;
        mdio_write(4, adv);
        mdio_write(0, 0x1200);
        return 0;
    default:
        return -17;
    }
}
