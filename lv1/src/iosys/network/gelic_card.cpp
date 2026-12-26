#include "gelic.h"

static const u64 BROADCAST = 0xFFFFFFFFFFFFUL;

inline __attribute__((used)) void gelic_set_mac_address(u64 port, u64 mac)
{
    u32 hi = mac >> 32;
    switch (port) {
    case 0:
        gelic_reg(0x500) = hi | 0x80000;
        gelic_reg(0x504) = (u32)mac;
        break;
    case 1:
        gelic_reg(0x508) = hi | 0x40000;
        gelic_reg(0x50C) = (u32)mac;
        break;
    }
}

inline __attribute__((used)) void gelic_disable_mac_address(u64 port)
{
    switch (port) {
    case 0:
        gelic_reg(0x500) &= ~0x80000U;
        break;
    case 1:
        gelic_reg(0x508) &= ~0x40000U;
        break;
    }
}

inline __attribute__((used)) void gelic_accept_all_multicast(u64 port, int both)
{
    u32 bits = port == 0 ? 0x08080808 : port == 1 ? 0x04040404 : 0;
    if (both)
        bits |= 0x10101010;
    for (u64 off = 0x400; off != 0x500; off += 4)
        gelic_reg(off) |= bits;
}

inline __attribute__((used)) void gelic_reject_all_multicast(u64 port)
{
    u32 bits;
    switch (port) {
    case 0: bits = ~0x08080808U; break;
    case 1: bits = ~0x04040404U; break;
    default: bits = ~0U; break;
    }
    for (u64 off = 0x400; off != 0x500; off += 4)
        gelic_reg(off) &= bits;
}

inline __attribute__((used)) void gelic_accept_multicast(u64 port, u64 mac, int both)
{
    u32 hash = gelic_mac_hash(mac);
    u32 lane = hash & 3;
    u32 bit;
    switch (port) {
    case 0:
        switch (lane) {
        case 0: bit = 0x8000000; break;
        case 1: bit = 0x80000; break;
        case 2: bit = 0x800; break;
        case 3: bit = 8; break;
        default: return;
        }
        break;
    case 1:
        switch (lane) {
        case 0: bit = 0x4000000; break;
        case 1: bit = 0x40000; break;
        case 2: bit = 0x400; break;
        case 3: bit = 4; break;
        default: return;
        }
        break;
    default:
        return;
    }
    if (both) {
        switch (lane) {
        case 0: bit |= 0x10000000; break;
        case 1: bit |= 0x100000; break;
        case 2: bit |= 0x1000; break;
        case 3: bit |= 0x10; break;
        }
    }
    gelic_reg(0x400 + (u64)(hash & ~3U)) |= bit;
}

void gelic_card::enable_rx_irq()
{
    u64 port = m_port;
    m_rx_irq = true;
    volatile u32 &r = gelic_reg(0x578);
    u32 v = r;
    switch (port) {
    case 0:
        v |= 0x80000;
        break;
    case 1:
        v |= 0x40000;
        break;
    }
    r = v;
}

void gelic_card::disable_rx_irq()
{
    u64 port = m_port;
    volatile u32 &r = gelic_reg(0x578);
    u32 v = r;
    switch (port) {
    case 0:
        v &= ~0x80000U;
        break;
    case 1:
        v &= ~0x40000U;
        break;
    }
    r = v;
    m_rx_irq = false;
}

void gelic_card::stop_rx_dma()
{
    u64 port = m_port;
    volatile u32 &r = gelic_reg(0x578);
    u32 v = r;
    switch (port) {
    case 0:
        v &= ~0x80000U;
        break;
    case 1:
        v &= ~0x40000U;
        break;
    }
    r = v;
    gelic_disable_mac_address(port);
    gelic_reject_all_multicast(port);
    if (port != 0) {
        if (port == 1) {
            if ((int)gelic_reg(0xB04) < 0) {
                gelic_reg(0xB04) &= ~0x80000000U;
                while (((gelic_reg(0) & 0x20) == 0 || (gelic_reg(4) & 0x02081800) == 0)
                       && (gelic_reg(0) & 0x10000) == 0)
                    ;
                gelic_reg(0) = 0x10000;
                m_rx_running = 0;
            }
        }
    } else {
        if ((int)gelic_reg(0xA04) < 0) {
            gelic_reg(0xA04) &= ~0x80000000U;
            while (((gelic_reg(0) & 0x20) == 0 || (gelic_reg(4) & 0x0410C000) == 0)
                   && (gelic_reg(0) & 0x20000) == 0)
                ;
            gelic_reg(0) = 0x20000;
            m_rx_running = 0;
        }
    }
}

static inline int gelic_set_frame_mode(u64 port)
{
    gelic_reg(0xF00) = 0;
    int st = 0;
    u32 mode = 0x1000;
    if (port != 0) {
        st = -17;
        mode = 0;
        if (port == 1) {
            st = 0;
            mode = 0x100;
        }
    }
    gelic_reg(0x64) = mode;
    return st;
}

gelic_card::gelic_card(int *status, u64 port, net_port *owner)
{
    m_owner = owner;
    m_broadcast = true;
    m_rx_irq = false;
    m_port = port;
    m_rx_running = 0;
    m_all_multicast = false;
    if (port == 0)
        gelic_reg(0x2C) = 0x10001;
    else if (port == 1)
        gelic_reg(0x30) = 0x10001;
    else {
        *status = -17;
        return;
    }
    *status = gelic_set_frame_mode(m_port);
    if (*status == 0) {
        for (int i = 0; i < 32; i++)
            m_multicast[i] = 0;
        gelic_reg(0x578) |= 0x8000000;
        *status = 0;
    }
}

int gelic_card::start_rx_dma(u64 bus_addr)
{
    if (gelic_compare_and_swap(&m_rx_running, 0, 1) != 0)
        return -9;
    if (m_port != 0) {
        if (m_port == 1) {
            gelic_reg(0xB00) = bus_addr;
            gelic_reg(0xB04) |= 0x80000000;
        }
    } else {
        gelic_reg(0xA00) = bus_addr;
        gelic_reg(0xA04) |= 0x80000000;
    }
    gelic_set_mac_address(m_port, m_owner->m_mac);
    if (m_rx_irq) {
        u32 v = gelic_reg(0x578);
        if (m_port != 0) {
            if (m_port == 1)
                v |= 0x40000;
        } else
            v |= 0x80000;
        gelic_reg(0x578) = v;
    }
    if (m_all_multicast) {
        gelic_accept_all_multicast(m_port, 0);
        return 0;
    }
    for (int i = 0; i < 32; i++)
        if (m_multicast[i] != 0)
            gelic_accept_multicast(m_port, m_multicast[i], 0);
    if (m_broadcast)
        gelic_accept_multicast(m_port, BROADCAST, 0);
    return 0;
}

int gelic_card::remove_multicast(u64 mac, u64 all)
{
    if (all == 1) {
        for (int i = 0; i < 32; i++)
            m_multicast[i] = 0;
        m_all_multicast = false;
        if (m_rx_running == 0)
            return 0;
        gelic_reject_all_multicast(m_port);
        if (m_broadcast)
            gelic_accept_multicast(m_port, BROADCAST, 0);
        return 0;
    }
    if (m_all_multicast)
        goto fail;
    if ((mac & 0x10000000000UL) == 0 || (mac & 0xFFFF000000000000UL) != 0 || mac == BROADCAST)
        return -17;
    u32 i;
    for (i = 0; i < 32; i++)
        if (m_multicast[i] == mac) {
            m_multicast[i] = 0;
            break;
        }
    if (i == 32)
        goto fail;
    if (m_rx_running == 0)
        return 0;
    gelic_reject_all_multicast(m_port);
    for (int i = 0; i < 32; i++)
        if (m_multicast[i] != 0)
            gelic_accept_multicast(m_port, m_multicast[i], 0);
    if (m_broadcast)
        gelic_accept_multicast(m_port, BROADCAST, 0);
    return 0;
fail:
    return -6;
}

int gelic_card::add_multicast(u64 mac, u64 all)
{
    if (all == 1) {
        m_all_multicast = true;
        for (int i = 0; i < 32; i++)
            m_multicast[i] = 0;
        if (m_rx_running != 0)
            gelic_accept_all_multicast(m_port, 0);
        return 0;
    }
    if ((mac & 0x10000000000UL) == 0 || (mac & 0xFFFF000000000000UL) != 0)
        return -17;
    if (m_all_multicast || mac == BROADCAST)
        return 0;
    u32 free = 32;
    for (int i = 0; i < 32; i++) {
        if (m_multicast[i] == 0 && free == 32)
            free = i;
        if (m_multicast[i] == mac)
            return -7;
    }
    if (free == 32)
        return -2;
    m_multicast[free] = mac;
    if (m_rx_running == 0)
        return 0;
    gelic_accept_multicast(m_port, mac, 0);
    return 0;
}
