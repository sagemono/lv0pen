#define SPIN_LOCK_PLAIN_DTOR
#include "gelic_phy_view.h"

class marvell_phy : public gelic_phy {
public:
    spin_lock m_lock;
    volatile bool m_link;
    volatile bool m_full_duplex;
    volatile int m_speed;

    marvell_phy();
    ~marvell_phy() { }

    int get_speed(u32 port, int *speed)
    {
        if (port == 2) {
            *speed = m_speed;
            return 0;
        }
        *speed = 0;
        return 0;
    }
    u32 port_count() { return 3; }
    bool link_up(u32 port)
    {
        if (port == 2)
            return m_link;
        return false;
    }
    bool full_duplex(u32 port)
    {
        if (port == 2)
            return m_full_duplex;
        return false;
    }
    void update(u32 port, u64 unused, u16 status);
    void restart(u32)
    {
        m_link = false;
        m_full_duplex = false;
        m_speed = 0;
    }
    void reset();
    long setup();
    int set_mode(u32 port, u64 mode);

    u32 model() { return (m_id >> 4) & 0x3F; }
    void soft_reset();
    void set_eee(bool on);
    void fixup();
};

static inline volatile u32 &mdio_cmd()
{
    return *(volatile u32 *)((GELIC_PHY_WINDOW->m_ea + 0x70) | 0x8000000000000000UL);
}
static inline u32 mdio_poll()
{
    for (int i = 1000; i != 0; i--)
        if ((int)mdio_cmd() >= 0)
            return mdio_cmd();
    return 0;
}
void marvell_phy::update(u32, u64, u16 status)
{
    if (status & 0x400)
        m_link = true;
    else
        m_link = false;
    if (link_up(2)) {
        if (status & 0x2000)
            m_full_duplex = true;
        else
            m_full_duplex = false;
        u32 speed = status & 0xC000;
        if (speed == 0x4000)
            m_speed = 100;
        else if (speed == 0x8000)
            m_speed = 1000;
        else if (speed != 0) {
            m_speed = 0;
            m_full_duplex = false;
        } else
            m_speed = 10;
    } else {
        m_link = false;
        m_full_duplex = false;
        m_speed = 0;
    }
}

void marvell_phy::reset()
{
    spin_lock::lock g(&m_lock);
    u32 v;
    MDIO_READ_SPLIT(0x13, v);
    v = 0;
    MDIO_READ_SPLIT(0x11, v);
    update(2, 0, v);
    if (link_up(2)) {
        u64 mode;
        switch (m_speed) {
        case 100: mode = 0x20; break;
        case 1000: mode = 0x40; break;
        case 10: mode = 0x10; break;
        default: mode = 0; break;
        }
        if (m_full_duplex)
            mode |= 2;
        g_net_controller->set_link(mode);
    }
    g_gelic_irq->m_link_changed = true;
}

void marvell_phy::soft_reset()
{
    u32 v = 0;
    MDIO_READ(0, v);
    mdio_write((u16)(v | 0x8000) | 0x200000);
    for (int i = 0; ; ) {
        MDIO_READ(0, v);
        if ((short)v >= 0)
            break;
        iosys_udelay(1);
        if (i++ == 9)
            break;
    }
}

void marvell_phy::set_eee(bool on)
{
    mdio_write(MDIO_WRITE_CMD(0x16, 0x12));
    u16 v = 0;
    MDIO_READ(0, v);
    if (on)
        mdio_write((u16)v | 0x200001);
    else
        mdio_write((v & 0xFFFE) | 0x200000);
    mdio_write(MDIO_WRITE_CMD(0x16, 0));
    mdio_write(MDIO_WRITE_CMD(0x0D, 7));
    mdio_write(MDIO_WRITE_CMD(0x0E, 0x3C));
    mdio_write(MDIO_WRITE_CMD(0x0D, 0x4007));
    if (on)
        mdio_write(MDIO_WRITE_CMD(0x0E, 6));
    else
        mdio_write(MDIO_WRITE_CMD(0x0E, 0));
    mdio_write(MDIO_WRITE_CMD(0x16, 0));
    soft_reset();
}

long marvell_phy::setup()
{
    mdio_write(MDIO_WRITE_CMD(0x16, 0));
    u32 v = 0;
    MDIO_READ(0x10, v);
    v = (v & ~0x7000) | 0x3800;
    mdio_write(v | 0x300000);
    u32 st = 0;
    MDIO_READ(0x11, st);
    update(2, 0, st);
    if (model() == 0x29) {
        MDIO_READ(0x1A, v);
        v |= 0x8000;
        mdio_write((u16)v | 0x3A0000);
    }
    if (model() == 36 || model() == 41) {
        mdio_write(MDIO_WRITE_CMD(0x16, 2));
        MDIO_READ(0x15, v);
        mdio_write((u16)v | 0x350030);
    }
    mdio_write(MDIO_WRITE_CMD(0x16, 3));
    if (model() == 36 || model() == 40)
        mdio_write(MDIO_WRITE_CMD(0x10, 0x1210));
    if (model() == 41 || model() == 29) {
        mdio_write(MDIO_WRITE_CMD(0x12, 0x4985));
        if (model() == 0x29) {
            mdio_write(MDIO_WRITE_CMD(0x16, 0xFF));
            mdio_write(MDIO_WRITE_CMD(0x18, 0x1400));
            mdio_write(MDIO_WRITE_CMD(0x17, 0x2000));
        }
    }
    mdio_write(MDIO_WRITE_CMD(0x16, 0));
    mdio_write(MDIO_WRITE_CMD(0x12, 0xEC00));
    soft_reset();
    return 0;
}

void marvell_phy::fixup()
{
    mdio_write(MDIO_WRITE_CMD(0x16, 0xFF));
    mdio_write(MDIO_WRITE_CMD(0x11, 0x214B));
    mdio_write(MDIO_WRITE_CMD(0x10, 0x2144));
    mdio_write(MDIO_WRITE_CMD(0x11, 0x0C28));
    mdio_write(MDIO_WRITE_CMD(0x10, 0x2146));
    mdio_write(MDIO_WRITE_CMD(0x11, 0xB233));
    mdio_write(MDIO_WRITE_CMD(0x10, 0x214D));
    mdio_write(MDIO_WRITE_CMD(0x11, 0xCC0C));
    mdio_write(MDIO_WRITE_CMD(0x10, 0x2159));
    mdio_write(MDIO_WRITE_CMD(0x16, 0xFB));
    mdio_write(MDIO_WRITE_CMD(0x07, 0xC00D));
    mdio_write(MDIO_WRITE_CMD(0x16, 0));
    mdio_write(MDIO_WRITE_CMD(0x16, 0xFC));
    u32 v = 0;
    MDIO_READ(1, v);
    mdio_write((u16)(v | 0x8000) | 0x210000);
}

marvell_phy::marvell_phy()
{
    m_id = 0;
    volatile u32 &r = mdio_cmd();
    r = MDIO_READ_CMD(2);
    u16 hi = 0;
    for (int i = 1000; i != 0; i--)
        if ((int)mdio_cmd() >= 0) {
            hi = mdio_cmd();
            break;
        }
    r = MDIO_READ_CMD(3);
    u32 lo = mdio_poll();
    m_id = hi << 16 | (u16)lo;
    if (model() == 0x1D) {
        fixup();
        set_eee(false);
    }
}

int marvell_phy::set_mode(u32 port, u64 mode)
{
    spin_lock::lock g(&m_lock);
    restart(port);
    volatile u32 &r = mdio_cmd();
    r = MDIO_READ_CMD(4);
    u16 adv = 0;
    for (int i = 1000; i != 0; i--)
        if ((int)mdio_cmd() >= 0) {
            adv = mdio_cmd();
            break;
        }
    r = MDIO_READ_CMD(9);
    u16 gig = 0;
    for (int i = 1000; i != 0; i--)
        if ((int)mdio_cmd() >= 0) {
            gig = mdio_cmd() & 0xFCFF;
            break;
        }
    adv &= 0xFE1F;
    u32 bmcr;
    switch (mode) {
    case 0:
        bmcr = 0x0800;
        break;
    case 4:
        adv |= 0x1E0;
        gig |= 0x200;
        bmcr = 0x1340;
        break;
    case 0x10:
        bmcr = 0;
        break;
    case 0x12:
        bmcr = 0x100;
        break;
    case 0x20:
        bmcr = 0x2000;
        break;
    case 0x22:
        bmcr = 0x2100;
        break;
    case 0x42:
        gig |= 0x200;
        bmcr = 0x1340;
        break;
    default:
        return -17;
    }
    mdio_write(MDIO_WRITE_CMD(0, bmcr));
    mdio_write((u16)adv | 0x240000);
    mdio_write((u16)gig | 0x290000);
    soft_reset();
    return 0;
}
