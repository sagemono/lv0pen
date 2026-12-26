#define GELIC_INIT
#include "gelic.h"
#include "eurus_request.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

u32 mode_request::s_busy;
u32 port_request::s_busy;

int mode_request::claim_one()
{
    return claim(&s_busy);
}

int mode_request::start()
{
    switch (m_step) {
    case 2:
        cmd_1109((u8)m_a, m_b >> 48, m_b >> 32, m_b >> 16, m_b);
        break;
    case 3:
        m_step = 0;
        return 0;
    }
    if (m_step == 0)
        return 0;
    return g_eurus_dma->send(m_buffer, 1);
}

int port_request::start()
{
    switch (m_step) {
    case 0:
    case 1:
        break;
    case 2:
        cmd_1115_a(m_a, false);
        break;
    case 3:
        if (m_b & 0x10)
            cmd_1115_d(m_a, 0);
        else if (m_b & 0x20)
            cmd_1115_d(m_a, 1);
        else if (m_b & 0x40)
            cmd_1115_d(m_a, 2);
        else
            goto skip;
        break;
    case 4:
        if (m_b == 0 || (m_b & 4))
            goto skip;
        if (m_b & 2)
            cmd_1115_c(m_a, true);
        else
            cmd_1115_c(m_a, false);
        break;
    case 5:
        if (!(m_b & 4))
            goto skip;
        cmd_1115_b(m_a, true);
        break;
    case 6:
        cmd_1103(27, 12, 0);
        break;
    case 7:
        cmd_1103(27, 11, 0xA000);
        break;
    case 8:
        m_step = 0;
        return 0;
    }
    if (m_step == 0)
        return 0;
    return g_eurus_dma->send(m_buffer, 1);
skip:
    m_step++;
    return -16;
}

int init_request::start()
{
    u32 v;
    switch (m_step) {
    case 0:
    case 1:
        break;
    case 2: cmd_112d(); break;
    case 3: cmd_1103(27, 13, (u16)(g_net_state->m_port->m_mac >> 32)); break;
    case 4: cmd_1103(27, 14, (u16)(g_net_state->m_port->m_mac >> 16)); break;
    case 5: cmd_1103(27, 15, (u16)g_net_state->m_port->m_mac); break;
    case 6: cmd_1103(27, 12, 143); break;
    case 7: cmd_1103(27, 11, 0xB700); break;
    case 8: cmd_1031(0); break;
    case 9: cmd_1041(g_net_state->m_port->m_mac); break;
    case 10: cmd_01fb(); break;
    case 11:
        if (!g_eurus->port_usable(0))
            goto skip;
        cmd_1129(0, 1024);
        break;
    case 12:
        if (!g_eurus->port_usable(1))
            goto skip;
        cmd_1129(1, 1024);
        break;
    case 13:
        if (!g_eurus->port_usable(2))
            goto skip;
        cmd_1129(2, 1024);
        break;
    case 14: cmd_110d(); break;
    case 15: cmd_111d(0, 288); break;
    case 16: cmd_111d(1, 289); break;
    case 17: cmd_111d(2, 290); break;
    case 18: cmd_111d(3, 256); break;
    case 19: cmd_111d(12, 262); break;
    case 20: cmd_111d(4, 257); break;
    case 21: cmd_111d(5, 258); break;
    case 22: cmd_111d(6, 259); break;
    case 23: cmd_111d(7, 260); break;
    case 24: cmd_111d(8, 261); break;
    case 25: cmd_111d(10, 291); break;
    case 26: cmd_111d(9, 292); break;
    case 27: cmd_111d(11, 293); break;
    case 28: cmd_111d(13, 294); break;
    case 29: cmd_111d(14, 295); break;
    case 30: cmd_111d(15, 296); break;
    case 31:
        v = 0x33332333;
        if (g_eurus->port_usable(0) && g_eurus->port_usable(1) && g_eurus->port_usable(2))
            v = 0x33332003;
        cmd_1121(288, 62, v);
        break;
    case 32:
        v = 0x33332333;
        if (g_eurus->port_usable(0) && g_eurus->port_usable(1) && g_eurus->port_usable(2))
            v = 0x33332030;
        cmd_1121(289, 62, v);
        break;
    case 33:
        v = 0x33332333;
        if (g_eurus->port_usable(0) && g_eurus->port_usable(1) && g_eurus->port_usable(2))
            v = 0x33332300;
        cmd_1121(290, 62, v);
        break;
    case 34: cmd_1121(256, 1, 0x33302333); break;
    case 35: cmd_1121(262, 0, 0x33332333); break;
    case 36: cmd_1121(257, 62, 0x33302111); break;
    case 37: cmd_1121(258, 62, 0x33302111); break;
    case 38: cmd_1121(259, 62, 0x33302111); break;
    case 39: cmd_1121(260, 62, 0x33302111); break;
    case 40: cmd_1121(261, 62, 0x33302333); break;
    case 41: cmd_1121(291, 1, 0x33323333); break;
    case 42: cmd_1121(292, 62, 0x33323111); break;
    case 43: cmd_1121(293, 0, 0x33323333); break;
    case 44:
        v = 0x33333133;
        if (g_eurus->port_usable(0) && g_eurus->port_usable(1) && g_eurus->port_usable(2))
            v = 0x33333111;
        cmd_1121(294, 0, v);
        break;
    case 45: cmd_1121(295, 62, 0x33323333); break;
    case 46: cmd_1121(296, 0, 0x33333331); break;
    case 47: cmd_1123(); break;
    case 48: cmd_1103(27, 4, 3202); break;
    case 49:
        if (!g_eurus->port_usable(0))
            goto skip;
        cmd_1103(16, 4, 119);
        break;
    case 50:
        if (!g_eurus->port_usable(0))
            goto skip;
        cmd_1103(0, 0, 4416);
        break;
    case 51:
        if (!g_eurus->port_usable(1))
            goto skip;
        cmd_1103(17, 4, 119);
        break;
    case 52:
        if (!g_eurus->port_usable(1))
            goto skip;
        cmd_1103(1, 0, 4416);
        break;
    case 53:
        if (!g_eurus->port_usable(2))
            goto skip;
        cmd_1103(18, 4, 119);
        break;
    case 54:
        if (!g_eurus->port_usable(2))
            goto skip;
        cmd_1103(2, 0, 4416);
        break;
    case 55: cmd_1103(27, 4, 19586); break;
    case 56: cmd_0029(); break;
    case 57: cmd_110b(0, 0x200000); break;
    case 58: cmd_1109(1, 0, 10005, 9, 18); break;
    case 59:
        if (!(g_net_state->m_flags & 4))
            goto skip;
        cmd_1101(20, 8);
        break;
    case 60:
        if (!(g_net_state->m_flags & 4))
            goto skip;
        cmd_1103(20, 8, (u32)m_a | 48);
        break;
    case 61:
        if (!(g_net_state->m_flags & 8))
            goto skip;
        cmd_1101(19, 8);
        break;
    case 62:
        if (!(g_net_state->m_flags & 8))
            goto skip;
        cmd_1103(19, 8, (u32)m_a | 48);
        break;
    case 63:
        if (!(g_net_state->m_flags & 4) && !(g_net_state->m_flags & 8))
            goto skip;
        cmd_1101(27, 26);
        break;
    case 64:
        if (!(g_net_state->m_flags & 4) && !(g_net_state->m_flags & 8))
            goto skip;
        cmd_1103(27, 26, ((u32)m_a & ~0xFF00U) | 0x2200);
        break;
    case 65:
        m_step = 0;
        return 0;
    }
    if (m_step == 0)
        return 0;
    return g_eurus_dma->send(m_buffer, 0);
skip:
    m_step++;
    return -16;
}

mode_request::mode_request(u64 mode, u64 arg)
{
    m_a = mode;
    m_b = arg;
}

port_request::port_request(u32 port, u64 mode)
{
    m_a = port;
    m_b = mode;
}

int mode_request::answer(eurus_cmd_frame *)
{
    m_step++;
    g_eurus_cmd->submit(this);
    return m_step;
}

int port_request::answer(eurus_cmd_frame *)
{
    m_step++;
    g_eurus_cmd->submit(this);
    return m_step;
}

int port_request::claim_one()
{
    return claim(&s_busy);
}

int init_request::answer(eurus_cmd_frame *f)
{
    u8 *p = f->m_frame;
    u16 c = answer_command(p);
    if (c == 0x1102) {
        m_a = le32(*(u32 *)(p + 66));
    } else if (c == 0x110E) {
        if (g_net_state->m_flags & 1)
            m_step = 47;
    } else if (c == 0x1124) {
        eurus_dma *d = g_eurus_dma;
        g_eurus_vlan = true;
        d->m_filter = true;
    } else if (c == 0x1FC) {
        eurus_device *e = g_eurus;
        e->m_region = p[58];
        e->m_region_code = le16(be16(p + 60));
    }
    m_step++;
    g_eurus_cmd->submit(this);
    return m_step;
}
