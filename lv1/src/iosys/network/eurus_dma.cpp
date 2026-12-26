#define GELIC_INIT
#include "gelic.h"

eurus_dma::~eurus_dma()
{
}

static inline gelic_descriptor *prepare(eurus_buffer *b, u32 size)
{
    eurus_buffer_pool *pool = g_eurus_buffer_pool;
    gelic_descriptor *d = b->m_descr;
    gelic_hw_descr *hw = d->m_hw;
    u32 *w = (u32 *)hw;
    for (int i = 0; i < 8; i++)
        w[i] = 0;
    d->m_buffer = b;
    hw->status = (hw->status & 0x0FFFFFFF) | 0xA0000000;
    hw->buf_addr = b->m_data - pool->m_memory + pool->m_bus;
    hw->buf_size = size;
    return d;
}

int eurus_dma::add_rx_buffer()
{
    eurus_buffer *b = g_eurus_buffer_pool->get_event_buffer();
    if (b == 0)
        return -9;
    m_rx->push(prepare(b, 1536));
    return 0;
}

template class gelic_ring<0>;
template class gelic_ring<1>;

int eurus_dma::start()
{
    m_port = g_net_state->m_port8;
    if (m_port == 0 || (m_command = g_eurus_buffer_pool->get_command_buffer()) == 0)
        return -2;
    int r = g_net_state->open_port(m_port, 0);
    if (r == 0) {
        while (add_rx_buffer() == 0)
            ;
        net_port *p = m_port;
        if (p->m_status_indicator == (u64 *)-1)
            p->m_status_indicator = &m_events;
        p->m_irq_mask = 0x0980002000000800UL;
    }
    return r;
}

int eurus_dma::send(eurus_buffer *b, int mode)
{
    gelic_descriptor *keep = m_command->m_descr;
again:
    gelic_tx_ring *ring = m_tx;
    while (!ring->empty()) {
        gelic_descriptor *d = ring->m_slots[ring->m_tail];
        if (!d->done())
            break;
        ring->pop();
        if (keep == d)
            goto again;
        d->m_hw->buf_addr = 0;
        g_eurus_buffer_pool->put_buffer(d->m_buffer);
        ring = m_tx;
    }
    u32 size = b->m_cur - b->m_data;
    gelic_descriptor *d = prepare(b, size);
    volatile u32 *status = &d->m_hw->status;
    *status |= 0x40000;
    *status |= 0x80000;
    ring->push(d);
    if (mode == 1) {
        memcpy_stub((void *)m_command->m_data, (void *)b->m_data, size);
        m_command->m_cur = m_command->m_data + size;
        m_delay = 3000000;
        g_gelic_irq->start_timer(this);
    } else if (mode == 2) {
        m_delay = 3000000;
        g_gelic_irq->start_timer(this);
    }
    g_gelic_dma->start_tx_dma(m_port, m_tx->first()->m_bus, 0);
    return 0;
}

void eurus_dma::fire()
{
    send(m_command, 2);
}

void eurus_dma::receive()
{
    for (;;) {
        gelic_rx_ring *ring = m_rx;
        if (ring->empty())
            return;
        gelic_descriptor *d = ring->m_slots[ring->m_tail];
        if (!d->done())
            return;
        gelic_hw_descr *hw = d->m_hw;
        ring->pop();
        hw->buf_addr = 0;
        eurus_buffer *b = d->m_buffer;
        if ((hw->result & 0x71EB8000) == 0
            && (!m_filter || (*(u16 *)b->m_data & 0xFFF) == 0x106)) {
            b->m_data += 2;
            b->m_cur += hw->pad[2];
            if (m_listener != 0)
                m_listener->deliver(b);
        }
        g_eurus_buffer_pool->put_buffer(b);
        while (add_rx_buffer() == 0)
            ;
    }
}

void eurus_dma::interrupt()
{
    if (m_events & 0x800) {
        receive();
        gelic_descriptor *d = m_rx->first();
        m_port->m_card->start_rx_dma(d->m_bus);
    }
    if (m_events & 0x0800000000000000UL)
        receive();
}

struct eurus_addresses {
    u8 src[6];
    u8 dst[6];
};

void eurus_get_dst(eurus_buffer *b, u64 *mac)
{
    *mac = 0;
    for (u32 i = 0; i < 6; i++) {
        *mac <<= 8;
        *mac |= ((eurus_addresses *)b->m_data)->dst[i];
    }
}

void eurus_put_src(eurus_buffer *b, u64 mac)
{
    for (u32 i = 0; i < 6; i++) {
        ((eurus_addresses *)b->m_data)->src[5 - i] = mac;
        mac >>= 8;
    }
}

void eurus_put_dst(eurus_buffer *b, u64 mac)
{
    for (u32 i = 0; i < 6; i++) {
        ((eurus_addresses *)b->m_data)->dst[5 - i] = mac;
        mac >>= 8;
    }
}

void eurus_queue::clear()
{
    m_size = 0;
    m_data = 0;
}

eurus_dma::eurus_dma(int *status) : m_listener(0), m_filter(false), m_command(0)
{
    gelic_tx_ring *tx = new (std::nothrow) gelic_tx_ring(6, 7, status);
    m_tx = tx;
    if (tx == 0) {
        *status = -2;
        return;
    }
    if (*status != 0)
        return;
    gelic_rx_ring *rx = new (std::nothrow) gelic_rx_ring(10, 11, status);
    m_rx = rx;
    if (rx == 0) {
        *status = -2;
        return;
    }
    if (*status != 0)
        return;
    *status = 0;
}
