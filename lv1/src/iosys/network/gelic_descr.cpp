#include "cellos_std.h"
#include "net_port.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

typedef unsigned int u32;
typedef unsigned long u64;

struct gelic_hw_descriptor {
    u32 buf_addr;
    u32 buf_size;
    u32 next_descr_addr;
    u32 dmac_cmd_status;
    u32 result_size;
    u32 valid_size;
    u32 data_status;
    u32 data_error;
};

class gelic_descr_base {
public:
    volatile gelic_hw_descriptor *m_hw;

    virtual ~gelic_descr_base() { }
    virtual void reset() = 0;
    virtual bool clean() = 0;
    virtual bool card_owned() = 0;
    virtual bool done() = 0;

    u32 dma_status() { return m_hw->dmac_cmd_status >> 28; }
};

class gelic_tx_descr : public gelic_descr_base {
public:
    virtual ~gelic_tx_descr();
    void reset();
    bool clean();
    bool card_owned();
    bool done();
};

class gelic_rx_descr : public gelic_descr_base {
public:
    virtual ~gelic_rx_descr();
    void reset();
    bool clean();
    bool card_owned();
    bool done();
};

bool gelic_tx_descr::card_owned()
{
    return dma_status() == 0xA;
}

void gelic_tx_descr::reset()
{
    volatile gelic_hw_descriptor *d = m_hw;
    d->dmac_cmd_status = 0;
    d->result_size = 0;
    d->valid_size = 0;
    d->data_status = 0;
    d->data_error = 0;
    d->dmac_cmd_status = (d->dmac_cmd_status & 0x0FFFFFFF) | 0xA0000000;
    d->dmac_cmd_status |= 0x40000;
}

bool gelic_rx_descr::clean()
{
    return (m_hw->dmac_cmd_status & 0x1818) == 0;
}

gelic_tx_descr::~gelic_tx_descr() { }

bool gelic_tx_descr::clean()
{
    return dma_status() == 0xA;
}

bool gelic_rx_descr::done()
{
    volatile gelic_hw_descriptor *d = m_hw;
    if (d->valid_size == 0)
        return false;
    return (d->dmac_cmd_status >> 28) == 4;
}

bool gelic_rx_descr::card_owned()
{
    if (!clean())
        return false;
    return dma_status() == 0xA;
}

bool gelic_tx_descr::done()
{
    return dma_status() == 0;
}

void gelic_rx_descr::reset()
{
    volatile gelic_hw_descriptor *d = m_hw;
    d->dmac_cmd_status &= 0x800000;
    d->result_size = 0;
    d->valid_size = 0;
    d->data_status = 0;
    d->data_error = 0;
    d->dmac_cmd_status = (d->dmac_cmd_status & 0x0FFFFFFF) | 0xA0000000;
}

gelic_rx_descr::~gelic_rx_descr() { }

net_port::net_port(bool irq)
{
    m_state = 1;
    m_irq = irq;
    m_wol_arg = 0;
    m_mac = 0;
    m_card = 0;
    m_status_indicator = (u64 *)-1;
    m_buffer = 0;
    m_tx_pending = 0;
    m_irq_mask = 0;
}

void net_port::start() { }
