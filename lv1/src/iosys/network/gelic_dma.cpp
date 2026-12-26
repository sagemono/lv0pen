#define GELIC_INIT
#include "gelic.h"

gelic_dma::~gelic_dma()
{
}

typedef u32 __attribute__((may_alias)) gelic_u32_alias;
static inline volatile gelic_u32_alias &gelic_reg2(u64 off)
{
    return *(volatile gelic_u32_alias *)((g_gelic_device2->m_ea + off) | REAL_MODE);
}

int gelic_dma::start_tx_dma(net_port *s, u64 bus_addr, u64)
{
    spin_lock::lock l(&m_lock);
    net_port *cur = m_current;
    if (cur != 0) {
        switch ((int)__builtin_expect(cur == s && m_engine.m_halted, 0)) {
        case 0:
            break;
        default:
            return -24;
        }
        return -(int)(gelic_compare_and_swap64(&s->m_tx_pending, 0, bus_addr) != 0) & -9;
    }
    m_current = s;
    if (g_net_state->m_port8 == s)
        gelic_reg2(0x34) = (64 - gelic_cntlzd(7)) | 0xA0000000;
    if (m_engine.m_halted)
        return -24;
    m_engine.start(bus_addr);
    return 0;
}

void gelic_dma::tx_done()
{
    spin_lock::lock l(&m_lock);
    m_engine.m_halted = false;
    net_manager *n = g_net_state;
    net_port *s = n->m_port8;
    if (__builtin_expect(s->m_tx_pending != 0, 0)) {
        m_current = s;
        gelic_reg2(0x34) = (64 - gelic_cntlzd(7)) | 0xA0000000;
        if (!m_engine.m_halted)
            m_engine.start(s->m_tx_pending);
        s->m_tx_pending = 0;
        return;
    }
    s = n->m_port;
    if (__builtin_expect(s->m_tx_pending != 0, 0)) {
        m_current = s;
        gelic_reg2(0x34) = 31;
        if (!m_engine.m_halted)
            m_engine.start(s->m_tx_pending);
        s->m_tx_pending = 0;
        return;
    }
    m_current = 0;
    gelic_reg2(0x34) = 31;
}

int gelic_dma::stop_tx_dma(net_port *s)
{
    spin_lock::lock l(&m_lock);
    if (m_current != s) {
        s->m_tx_pending = 0;
        return 0;
    }
    if (!m_engine.stop())
        return -24;
    m_current = 0;
    return 0;
}

gelic_dma::gelic_dma(int *status) : m_current(0)
{
    *status = 0;
}
