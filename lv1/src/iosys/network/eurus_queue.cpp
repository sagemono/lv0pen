#define GELIC_INIT
#include "gelic.h"
#include "addr_pair.h"
#include "memory_segment.h"

#include "unit_counter.h"
static iosys_unit s_iosys_unit;

void eurus_queue::send_chunk()
{
    if (m_pos < m_size) {
        eurus_buffer *b = g_eurus_buffer_pool->get_command_buffer();
        eurus_dma *d = g_eurus_dma;
        eurus_frame_builder f(b, d->m_chip_mac, d->m_port->m_mac);
        m_chunk = f.finish(m_seq);
        u32 cmd = le32(f.m_frame->command);
        if (cmd == 1)
            m_state = 2;
        else if (cmd == 4)
            m_state = 3;
        d->send(b, 0);
        return;
    }
    eurus_device *e = g_eurus;
    io_irq_outlet *o = e->m_outlet;
    e->m_state = 1;
    if (o != 0)
        io_irq_outlet_raise(o);
}

void eurus_queue::configure()
{
    gelic_card *c = g_net_state->m_port8->m_card;
    u64 port = c->m_port;
    c->m_broadcast = false;
    gelic_reject_all_multicast(port);
    for (int i = 0; i < 32; i++)
        if (c->m_multicast[i] != 0)
            gelic_accept_multicast(c->m_port, c->m_multicast[i], 0);
    eurus_buffer *b = g_eurus_buffer_pool->get_command_buffer();
    eurus_frame_builder f(b, g_eurus_dma->m_chip_mac, g_eurus_dma->m_port->m_mac);
    f.finish_config(m_seq);
    eurus_dma *d = g_eurus_dma;
    m_state = 2;
    d->send(b, 0);
}

u64 eurus_dma_sync(void *dev, void *p, u64 n)
{
    eurus_queue *q = (eurus_queue *)dev;
    u64 pos = q->m_pos;
    if (pos + n > q->m_size)
        return 0;
    memcpy_stub(p, (void *)(q->m_data + pos), n);
    q->m_pos += n;
    return n;
}

void eurus_queue::deliver(eurus_buffer *b)
{
    eurus_frame_builder f;
    f.start(b);
    u32 cmd = le32(f.m_frame->command);
    u32 seq = le32(f.m_frame->seq);
    if (cmd != 6)
        return;
    if (seq == 0) {
        if (m_state != 3)
            return;
        void *cmdq = g_eurus_cmd;
        eurus_device *e = g_eurus;
        eurus_dma *d = g_eurus_dma;
        m_state = 4;
        if (cmdq != 0) {
            if (d->m_listener != 0)
                d->m_listener = (eurus_listener *)cmdq;
            else {
                gelic_rx_ring *q = d->m_rx;
                net_port *p = d->m_port;
                d->m_listener = (eurus_listener *)cmdq;
                gelic_descriptor *first = q->first();
                p->m_card->start_rx_dma(first->m_bus);
            }
        }
        io_irq_outlet *o = e->m_outlet;
        e->m_state = 3;
        if (o != 0)
            io_irq_outlet_raise(o);
    } else if (seq == 0xA5A5A5A5) {
        if (m_state == 1) {
            u64 mac;
            eurus_get_dst(b, &mac);
            eurus_frame_view *fr = f.m_frame;
            eurus_device *e = g_eurus;
            g_eurus_dma->m_chip_mac = mac;
            e->m_version[0] = le32(fr->arg[0]);
            e->m_version[1] = le32(fr->arg[1]);
            e->m_version[2] = le32(fr->arg[3]);
            configure();
        }
    } else if (m_state == 2) {
        if (m_seq + 1 == seq)
            m_seq = seq;
        else
            m_pos -= m_chunk;
        send_chunk();
    }
}

int eurus_queue::load(u64 data, u64 size)
{
    if (data == 0 || size == 0)
        return -17;
    m_pos = 0;
    m_size = size;
    m_data = data;
    eurus_device *e = g_eurus;
    if (e->m_state != 0) {
        e->m_state = 2;
        send_chunk();
    }
    return 0;
}

eurus_queue::~eurus_queue()
{
}

eurus_queue::eurus_queue(int *status)
    : m_state(1), m_pos(0), m_data(0), m_size(0), m_seq(1), m_chunk(0)
{
    *status = 0;
}
