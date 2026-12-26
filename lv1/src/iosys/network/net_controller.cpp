#define GELIC_INIT
#define NET_CONTROLLER_UNIT
#include "gelic.h"
#include "lpar_privilege.h"
#include "iosys_ioif.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

static inline volatile u32 &gelic_reg2(u64 off)
{
    return *(volatile u32 *)((g_gelic_device2->m_ea + off) | REAL_MODE);
}

void net_controller::phy_update(u16 port, u16 status, u16 aux)
{
    m_phy->update(port, status, aux);
}

void net_controller::phy_reset(u32)
{
    m_phy->reset();
}

class net_event {
public:
    virtual ~net_event() { }
};
class net_link_event : public net_event {
public:
    ~net_link_event();
};

net_link_event::~net_link_event()
{
}

int net_controller::set_port_mode(u32 port, u64 mode)
{
    if (((mode & 0x40) && !(mode & 2)) || port >= m_phy->port_count())
        return -17;
    net_manager *n = g_net_state;
    if (port > 2 || !n->m_port_present[port])
        return -17;
    if (n->m_wireless) {
        m_phy->restart(port);
        return g_eurus_cmd->set_port(port, mode);
    }
    return m_phy->set_mode(port, mode);
}

void gelic_phy_write(u32 value, u32 delay)
{
    volatile u32 &ctl = gelic_reg(0x100);
    u32 saved = ctl;
    u32 v = saved;
    if (saved & 0x60) {
        ctl = saved & ~0x60U;
        u32 r;
        do
            r = ctl;
        while (r & 0x60);
        v = r;
    }
    gelic_reg(0x100) = v & ~4U;
    iosys_udelay(delay);
    gelic_reg(0x100) = v | 4;
    gelic_reg(0x54) = value | 0x40000;
    gelic_reg(0x100) = saved | 4;
}

int gelic_init_mac(net_controller *)
{
    u32 expect[2];
    int r;
    expect[0] = 5;
    expect[1] = 0x40005;
    if ((r = gelic_write_and_wait(0xFF0, 5, expect, 2, 0)) != 0)
        return r;
    expect[0] = 0;
    expect[1] = 0x40000;
    if ((r = gelic_write_and_wait(0xFF0, 0, expect, 2, 0)) != 0)
        return r;
    expect[0] = 0x1D7F0105;
    expect[1] = 0x1D7B0105;
    if ((r = gelic_write_and_wait(0xFF0, 0x1D7F0105, expect, 2, 0)) != 0)
        return r;
    gelic_reg(0x88) = 0;
    gelic_reg(0x90) = 0;
    gelic_reg(0x98) = 0;
    gelic_reg(0xA0) = 0;
    gelic_reg(0xA8) = 0;
    gelic_reg(0xB0) = 0;
    gelic_reg(0x80) = 0x36;
    __asm__ volatile("eieio" ::: "memory");
    expect[0] = 0x105;
    expect[1] = 0x40105;
    if ((r = gelic_write_and_wait(0xFF0, 0x105, expect, 2, 0)) != 0)
        return r;
    expect[0] = 0x1D7F0105;
    expect[1] = 0x1D7B0105;
    if ((r = gelic_write_and_wait(0xFF0, 0x1D7F0105, expect, 2, 0)) != 0)
        return r;
    gelic_reg(0x10) = 0;
    gelic_reg(0x14) = 0;
    gelic_reg(0x18) = 0;
    gelic_reg(0x10) = 0;
    gelic_reg(0x14) = 0;
    gelic_reg(0x18) = 0;
    gelic_reg(0x260) = 0;
    gelic_reg(0x264) = 0;
    gelic_reg(0x68) &= ~2U;
    gelic_reg(0x280) = 0;
    gelic_reg(0x68) &= ~4U;
    gelic_reg(0x68) &= ~8U;
    for (int i = 0; i < 16; i++) {
        gelic_reg(0x580 + i * 8) = 0;
        gelic_reg(0x584 + i * 8) = 0;
    }
    gelic_reg(0x58) &= ~0x1000000U;
    return r;
}

void net_controller::set_link(u64 mode)
{
    u32 speed = gelic_reg(0x1B0);
    volatile u32 &ctl = gelic_reg(0x100);
    u32 v = ctl;
    if (v & 0x60) {
        ctl = v & ~0x60U;
        while (ctl & 0x60)
            ;
    }
    if (get_ioif()->is_chip_type4()) {
        if (mode & 0x40)
            gelic_reg(0x1B0) = 32;
        else if (mode & 0x20)
            gelic_reg(0x1B0) = 16;
        else if (mode & 0x10)
            gelic_reg(0x1B0) = 0;
    } else {
        if (mode & 0x40)
            gelic_reg(0x1B0) = speed | 1;
        else
            gelic_reg(0x1B0) = speed & ~1U;
    }
    u32 duplex = (mode & 2) ? v | 2 : v & ~2U;
    gelic_reg(0x100) = duplex;
}

int net_controller::arm_wake_on_lan()
{
    g_gelic_irq->disable();
    u32 armed = gelic_reg(0x68);
    if ((armed & 0xE) == 0)
        return -16;
    if (armed & 8) {
        if (m_wol_any_multicast)
            gelic_accept_all_multicast(0, 1);
        else
            for (int i = 0; i < 4; i++)
                if (m_wol_multicast[i] != 0)
                    gelic_accept_multicast(0, m_wol_multicast[i], 1);
    }
    if (!m_wol_any_unicast) {
        gelic_reg(0x58) |= 0x1000000;
        u64 off = 0x580;
        for (int i = 0; i < 16; i++) {
            u64 mac = m_wol_unicast[i];
            if (mac != 0) {
                gelic_reg(off) = mac >> 32;
                gelic_reg(off + 4) = mac;
                off += 8;
            }
        }
    }
    net_manager *n = g_net_state;
    g_gelic_dma->stop_tx_dma(n->m_port);
    g_gelic_dma->stop_tx_dma(n->m_port8);
    net_port *p = n->m_port;
    if (p->m_state == 2) {
        p->m_card->stop_rx_dma();
        p->close();
    }
    p = n->m_port8;
    if (p->m_state == 2) {
        p->m_card->stop_rx_dma();
        p->close();
    }
    gelic_reg(0x3C) = 0;
    gelic_reg(0x68) |= 1;
    u32 expect[1];
    expect[0] = 0x1C4D0105;
    int r = gelic_write_and_wait(0xFF0, 0x1C4D0105, expect, 1, 0);
    if (r != 0)
        return r;
    u32 wol = gelic_reg(0x68);
    if (wol & 2) {
        gelic_set_mac_address(0, (u64)gelic_reg(0x260) << 32 | gelic_reg(0x264));
        gelic_accept_multicast(0, 0xFFFFFFFFFFFFUL, 0);
    }
    if (wol & 4)
        gelic_accept_multicast(0, 0xFFFFFFFFFFFFUL, 0);
    expect[0] = 0x1C4D0101;
    return gelic_write_and_wait(0xFF0, 0x1C4D0101, expect, 1, 0);
}

null_phy::~null_phy()
{
}

static inline bool wol_address_ok(u64 mac, bool multicast)
{
    if (mac == 0)
        return false;
    if (((mac & 0x10000000000UL) != 0) != multicast)
        return false;
    if (mac & 0xFFFF000000000000UL)
        return false;
    return mac != 0xFFFFFFFFFFFFUL;
}

static inline int wol_add(u64 *list, int n, u64 mac)
{
    int free = n;
    for (int i = 0; i < n; i++) {
        if (list[i] != 0) {
            if (list[i] == mac)
                return -7;
        } else if (free == n)
            free = i;
    }
    if (free == n)
        return -2;
    list[free] = mac;
    return 0;
}

static inline int wol_remove(u64 *list, int n, u64 mac)
{
    for (int i = 0; i < n; i++)
        if (list[i] == mac) {
            list[i] = 0;
            return 0;
        }
    return -6;
}

int net_controller::wol_control(u64 code, u64 arg, u64 op, u64 *v1, u64 *v2)
{
    int r;
    switch (code) {
    case 1:
        if (op == 0) {
            gelic_reg(0x260) = 0;
            gelic_reg(0x264) = 0;
            gelic_reg(0x68) &= ~2U;
            r = 0;
        } else if (op == 1) {
            u64 mac = g_net_state->m_port->m_mac;
            if (mac == 0)
                return -16;
            gelic_reg(0x260) = mac >> 32;
            gelic_reg(0x264) = mac;
            gelic_reg(0x68) |= 2;
            r = 0;
        } else
            r = -17;
        break;
    case 2:
        if (op == 0) {
            gelic_reg(0x280) = 0;
            gelic_reg(0x68) &= ~4U;
            r = 0;
        } else if (op == 1) {
            u32 v = g_net_state->m_port->m_wol_arg;
            if (v == 0)
                return -16;
            gelic_reg(0x280) = v;
            gelic_reg(0x68) |= 4;
            r = 0;
        } else
            r = -17;
        break;
    case 3:
        if (op == 0) {
            gelic_reg(0x68) &= ~8U;
            r = 0;
        } else if (op == 1) {
            gelic_reg(0x68) |= 8;
            r = 0;
        } else
            r = -17;
        break;
    case 4:
        if (op > 1)
            r = -17;
        else if (op == 1) {
            m_wol_multicast[3] = 0;
            m_wol_any_multicast = true;
            m_wol_multicast[0] = 0;
            m_wol_multicast[1] = 0;
            m_wol_multicast[2] = 0;
            r = 0;
        } else if (!wol_address_ok(arg, true))
            r = -17;
        else if (m_wol_any_multicast)
            r = 0;
        else
            r = wol_add(m_wol_multicast, 4, arg);
        break;
    case 5:
        if (op > 1)
            r = -17;
        else if (op == 1) {
            m_wol_any_multicast = false;
            m_wol_multicast[0] = 0;
            m_wol_multicast[1] = 0;
            m_wol_multicast[2] = 0;
            m_wol_multicast[3] = 0;
            r = 0;
        } else if (m_wol_any_multicast)
            r = -6;
        else if (!wol_address_ok(arg, true))
            r = -17;
        else
            r = wol_remove(m_wol_multicast, 4, arg);
        break;
    case 6:
        if (op > 1)
            r = -17;
        else if (op == 1) {
            m_wol_any_unicast = true;
            for (int i = 0; i < 16; i++)
                m_wol_unicast[i] = 0;
            r = 0;
        } else if (!wol_address_ok(arg, false))
            r = -17;
        else if (m_wol_any_unicast)
            r = 0;
        else
            r = wol_add(m_wol_unicast, 16, arg);
        break;
    case 7:
        if (op > 1)
            r = -17;
        else if (op == 1) {
            for (int i = 0; i < 16; i++)
                m_wol_unicast[i] = 0;
            m_wol_any_unicast = false;
            r = 0;
        } else if (m_wol_any_unicast)
            r = -6;
        else if (!wol_address_ok(arg, false))
            r = -17;
        else
            r = wol_remove(m_wol_unicast, 16, arg);
        break;
    case 8:
        if (m_mac == 0)
            r = -10;
        else {
            *v1 = (long)m_mac_kind;
            *v2 = m_mac;
            r = 0;
        }
        break;
    default:
        r = -17;
        break;
    }
    return r;
}

int net_controller::do_control(net_port *s, u64 code, u64 a, u64 b, u64 c,
                               u64 *v1, u64 *v2)
{
    u64 r1 = 0, r2 = 0;
    int r;
    switch (code) {
    case 1:
        r1 = s->m_mac;
        r = 0;
        break;
    case 2: {
        if (a > 2)
            return -17;
        u32 port = a;
        if (m_phy->link_up(port))
            r1 |= 1;
        if (m_phy->full_duplex(port))
            r1 |= 2;
        int speed;
        r = m_phy->get_speed(port, &speed);
        if (r != 0)
            return r;
        if (speed == 100)
            r1 |= 0x20;
        else if (speed == 1000)
            r1 |= 0x40;
        else if (speed == 10)
            r1 |= 0x10;
        break;
    }
    case 3:
        r = set_port_mode(a, b);
        if (r != 0)
            return r;
        break;
    case 4:
        if (g_net_state->m_flags & 1)
            return -6;
        switch (a) {
        case 1: r1 = 292; break;
        case 2: r1 = 294; break;
        case 3: r1 = 295; break;
        case 4: r1 = 291; break;
        case 5: r1 = g_net_state->m_port_present[0] ? 296 : 294; break;
        case 16: r1 = 288; break;
        case 17: r1 = 289; break;
        case 18: r1 = 290; break;
        case 19: r1 = 261; break;
        case 20: r1 = 256; break;
        default: return -17;
        }
        r = 0;
        break;
    case 5:
        if (!lpar_is_privileged(t_partition->m_entry.m_id)
            && (a > 7 || ((1UL << a) & 0xC2) == 0))
            return -3;
        r = wol_control(a, b, c, &r1, &r2);
        if (r != 0)
            return r;
        break;
    case 6: {
        net_manager *n = g_net_state;
        if (!n->m_wireless && n->m_eurus_present)
            return -16;
        eurus_device *e = g_eurus;
        u64 mac = e->m_mac;
        u64 bssid = e->m_bssid;
        if (mac == (u64)-1 && bssid == (u64)-1)
            return -6;
        if (lpar_is_privileged(t_partition->m_entry.m_id)) {
            r1 = mac;
            r2 = bssid;
        } else
            r1 = mac & 0xFFFF000000000000UL;
        r = 0;
        break;
    }
    case 7:
        if (!g_net_state->m_wireless)
            return -16;
        if (a > 3)
            return -17;
        r = g_eurus_cmd->set_mode(a, b);
        if (r != 0)
            return r;
        break;
    case 8:
        if (!lpar_is_privileged(t_partition->m_entry.m_id))
            return -3;
        if (a == 1)
            return -20;
        if (a == 0)
            s->m_card->disable_rx_irq();
        else if (a == 2)
            s->m_card->enable_rx_irq();
        else
            return -17;
        r = 0;
        break;
    case 9:
        r = g_eurus_scan->control(a, b, c, &r1);
        if (r != 0)
            return r;
        break;
    case 10:
        r = g_eurus_scan->get_result(a, b, c, &r1, &r2);
        if (r != 0)
            return r;
        break;
    case 11:
        r = g_eurus_scan->get_status(&r1, &r2);
        if (r != 0)
            return r;
        break;
    case 0x8000000000000001UL:
        if (a == 0)
            return -17;
        s->m_wol_arg = a;
        r = 0;
        break;
    case 0x8000000000000002UL:
        if (a > 1)
            return -17;
        if (a == 0) {
            net_manager *n = g_net_state;
            if (!n->m_eurus_present)
                return -6;
            if (n->m_wireless)
                r1 = g_eurus->m_version[1];
            else
                r1 = *(u16 *)((char *)m_phy + 0x20);
        } else
            r1 = *(u32 *)((char *)m_phy + 8);
        r = 0;
        break;
    default:
        return -17;
    }
    *v1 = r1;
    *v2 = r2;
    return r;
}

int net_controller::control(net_port *s, u64 code, u64 a, u64 b, u64 c,
                            u64 *v1, u64 *v2)
{
    if (!s->m_irq)
        return -20;
    return do_control(s, code, a, b, c, v1, v2);
}

class gelic_descr_base {
public:
    virtual ~gelic_descr_base() { }
    virtual void v2();
    virtual void v3() = 0;
};
class gelic_descr : public gelic_descr_base {
public:
    u32 *m_cpu;
    u64 m_next;
    u32 m_bus;
    gelic_descr(u32 *cpu, u32 bus) : m_cpu(cpu), m_next(0), m_bus(bus) { }
    void v3();
};

int net_controller::read_mac()
{
    u64 handle = 0;
    iosys_mapped_region *map;
    int r = get_ioif()->device(0)->map_reserved(4096, &handle, &map, 12, 0xE000000000000000UL);
    if (r != 0)
        return r;
    u32 *frame = (u32 *)map->m_ea;
    u64 bus = map->m_region->m_base + map->m_offset;
    gelic_reg2(0x14) = (64 - gelic_cntlzd(7)) | 0xA0000000;
    gelic_descr d(frame + 384, bus + 1536);
    for (int i = 0; i < 8; i++)
        d.m_cpu[i] = 0;
    d.m_cpu[3] = (d.m_cpu[3] & 0x0FFFFFFF) | 0xA0000000;
    d.m_cpu[0] = bus;
    d.m_cpu[1] = 1536;
    gelic_reg(0xA00) = d.m_bus;
    gelic_reg(0xA04) |= 0x80000000;
    gelic_reg(0x64) = 4096;
    int i = 0;
    for (;;) {
        volatile u32 &st = gelic_reg(4);
        if (st & 0x4000) {
            st = 0x4000;
            unsigned char *b = (unsigned char *)frame + 8;
            unsigned char *m = (unsigned char *)&m_mac;
            m[0] = b[0];
            m[1] = b[1];
            m[2] = b[2];
            m[3] = b[3];
            m[5] = b[5];
            m[4] = b[4];
            m_mac >>= 16;
            break;
        }
        iosys_udelay(1);
        if (i++ == 999) {
            r = -24;
            break;
        }
    }
    gelic_reg2(0x14) = 31;
    get_ioif()->device(0)->release(map);
    return r;
}

extern char g_net_link_event_vtable[] __asm__("_ZTV14net_link_event");
extern char g_gelic_tx_descr_vtable[] __asm__("_ZTV14gelic_tx_descr");

extern char g_gelic_test_frames[];

int gelic_probe()
{
    return gelic_find_devices();
}

static inline u64 region_bus(iosys_mapped_region *m)
{
    return m->m_region->m_base + m->m_offset;
}
static inline u32 window_bits(u64 size)
{
    return 64 - gelic_cntlzd(0x100000000UL / size - 1);
}

int net_controller::init_dma()
{
    if (get_ioif()->is_chip_type4()) {
        gelic_reg(0x80) = 54;
        return 0;
    }
    u64 frames = (u64)g_gelic_test_frames;
    u64 page = frames & ~0xFFFUL;
    int off = frames - page;
    gelic_reg(0xE14) = 0;
    iosys_mapped_region *buf, *ring;
    int rc = get_ioif()->device(0)->map_reserved(0x8000, &page, &buf, 12, 0xE000000000000000UL);
    if (rc != 0)
        return rc;
    u64 ring_ea = 0;
    rc = get_ioif()->device(0)->map_reserved(4096, &ring_ea, &ring, 12, 0xE000000000000000UL);
    if (rc != 0)
        return rc;
    u64 ea = ring->m_ea;
    u64 bus = region_bus(ring);
    u32 delta = bus - ea;
    for (u64 r = 0x10; r <= 0x2C; r += 4)
        gelic_reg2(r) = 31;
    gelic_reg2(0x30) = window_bits(ring->m_size) | bus;
    gelic_reg2(0x34) = window_bits(buf->m_size) | region_bus(buf);
    gelic_reg(0xF00) = 0x40000;
    gelic_descriptor *d[4];
    for (int i = 0; i != 4; i++) {
        gelic_descriptor *p = (gelic_descriptor *)operator new(32, std::nothrow);
        if (p == 0)
            return -2;
        *(void **)p = g_gelic_tx_descr_vtable + 16;
        d[i] = p;
        p->m_hw = (gelic_hw_descr *)ea;
        p->m_bus = delta + ea;
        ea += 32;
    }
    gelic_descriptor *prev = 0;
    for (u32 i = 0; i != 4; i++) {
        gelic_descriptor *p = d[i];
        gelic_hw_descr *hw = p->m_hw;
        for (int j = 0; j < 8; j++)
            ((u32 *)hw)[j] = 0;
        hw->status = (hw->status & 0x0FFFFFFF) | 0xA0000000;
        hw->status |= 0x80000;
        u32 kind = 0;
        switch (i) {
        case 0: kind = 5; break;
        case 1: kind = 2; break;
        case 2: kind = 4; break;
        case 3: kind = 1; break;
        }
        hw->status |= kind << 16;
        p->m_buffer = 0;
        hw->buf_addr = region_bus(buf) + off + (i << 12);
        hw->buf_size = 4096;
        if (prev != 0)
            prev->m_hw->next = p->m_bus;
        prev = p;
    }
    gelic_reg(0xE00) = d[0]->m_bus;
    gelic_reg(0xE04) |= 0x80000000;
    while ((gelic_reg(0) & 0x1000000) == 0)
        ;
    gelic_reg(0) = 0x1000000;
    gelic_reg2(0x30) = 31;
    gelic_reg2(0x34) = 31;
    for (int i = 0; i != 4; i++)
        if (d[i] != 0)
            delete d[i];
    rc = get_ioif()->device(0)->release(buf);
    if (rc != 0)
        return rc;
    rc = get_ioif()->device(0)->release(ring);
    if (rc != 0)
        return rc;
    gelic_reg(0xE14) = 1;
    gelic_reg(0xF00) = 0;
    return 0;
}

struct marvell_switch_obj { char m[72]; marvell_switch_obj(); };
struct marvell_phy_obj { char m[24]; marvell_phy_obj(); };
struct gelic_mii_phy_obj { char m[24]; gelic_mii_phy_obj(); };

static inline u32 mdio_read(u32 cmd)
{
    volatile u32 &r = gelic_reg(0x70);
    r = cmd;
    for (int i = 1000; i != 0; i--)
        if ((int)r >= 0)
            return r;
    return 0;
}

int net_controller::init_phy()
{
    if (g_net_state->m_eurus_present) {
        m_phy = (gelic_phy *)new (std::nothrow) marvell_switch_obj;
    } else {
        null_phy *probe = new (std::nothrow) null_phy;
        if (probe == 0) {
            m_phy = 0;
            return -2;
        }
        probe->m_id = 0;
        u32 ctl = gelic_reg(0x100);
        u32 v = ctl;
        if (ctl & 0x60) {
            gelic_reg(0x100) = ctl & ~0x60;
            while (gelic_reg(0x100) & 0x60)
                ;
            v = gelic_reg(0x100);
        }
        gelic_reg(0x100) = v & ~4;
        iosys_udelay(10000);
        gelic_reg(0x100) = v | 4;
        gelic_reg(0x54) = 0x40010;
        gelic_reg(0x100) = ctl | 4;
        iosys_udelay(120);
        u32 hi = mdio_read(0x220000);
        u32 lo = mdio_read(0x230000) & 0xFFFF;
        m_phy = probe;
        probe->m_id = lo | hi << 16;
        m_phy->setup();
        u32 id = m_phy->m_id;
        delete m_phy;
        m_phy = 0;
        if (id >> 10 == 0x5043) {
            u32 model = (id >> 4) & 0x3F;
            if (model > 41 || ((1UL << model) & 0x31020000000UL) == 0)
                return -20;
            m_phy = (gelic_phy *)new (std::nothrow) marvell_phy_obj;
        } else if (id >> 10 == 0x50EF) {
            m_phy = (gelic_phy *)new (std::nothrow) gelic_mii_phy_obj;
        } else {
            return -20;
        }
    }
    gelic_phy *phy = m_phy;
    if (phy == 0)
        return -2;
    gelic_reg(0x58) = 1;
    gelic_reg(0x50) = 0;
    gelic_reg(0x7C) = 0x10000000;
    gelic_reg(0x930) = 0xFFDF0020;
    gelic_reg(0x7C) = 0;
    gelic_reg(0x5C) = 0x7F707F71;
    gelic_reg(0x108) = 2312;
    gelic_reg2(0x10) = (64 - gelic_cntlzd(3)) | 0xC0000000;
    gelic_reg2(0x14) = 31;
    gelic_reg2(0x30) = (64 - gelic_cntlzd(3)) | 0xC0000000;
    gelic_reg2(0x18) = (64 - gelic_cntlzd(7)) | 0xA0000000;
    gelic_reg2(0x1C) = 31;
    gelic_reg(0x7C) = 0x10000000;
    gelic_reg(0x934) = 0x400040;
    gelic_reg(0x7C) = 0;
    gelic_reg(0x1B0) = 1;
    gelic_reg(0x100) |= 0x63;
    return phy->setup();
}

int net_controller::init()
{
    volatile u32 &ckctrl = gelic_reg(0xFF0);
    bool was_set = ckctrl == 0;
    padc0 = was_set;
    if (!was_set && g_net_state->pad1a) {
        ckctrl = 0x1D7F0105;
        gelic_reject_all_multicast(0);
        gelic_disable_mac_address(0);
        u32 st = gelic_reg(0);
        if (st & 0x1000)
            m_mac_kind = 1;
        else if (st & 0x800)
            m_mac_kind = 2;
        else if (st & 0x400)
            m_mac_kind = 3;
        if (m_mac_kind != 0)
            read_mac();
    }
    int rc = gelic_init_mac(this);
    if (rc != 0)
        return rc;
    rc = init_dma();
    if (rc != 0)
        return rc;
    return init_phy();
}

template <class T> static inline int net_create(T *&g)
{
    int status = 0;
    if (g == 0) {
        T *p = new (std::nothrow) T(&status);
        g = p;
        if (p == 0)
            return -2;
    }
    return status;
}

net_controller::net_controller(int *status)
{
    *(void **)pad0 = g_net_link_event_vtable + 16;
    m_mac = 0;
    padc0 = 1;
    m_wol_any_multicast = false;
    m_phy = 0;
    m_mac_kind = 0;
    m_wol_any_unicast = false;
    for (int i = 0; i < 16; i++)
        m_wol_unicast[i] = 0;
    for (int i = 0; i < 4; i++)
        m_wol_multicast[i] = 0;
    int rc = gelic_find_devices();
    *status = rc;
    if (rc != 0)
        return;
    rc = init();
    *status = rc;
    if (rc != 0)
        return;
    rc = net_create(g_gelic_dma);
    *status = rc;
    if (rc != 0)
        return;
    rc = net_create(g_gelic_irq);
    *status = rc;
    if (rc != 0)
        return;
    gelic_reg(0x10) = 0xFFFFFFFE;
    gelic_reg(0x14) = 0xFFFFFFFF;
    gelic_reg(0x18) = 0;
}
