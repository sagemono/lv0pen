#define GELIC_INIT
#include "gelic.h"
#include "eurus_request.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

u32 raw_request::s_busy;

int raw_request::claim_one()
{
    return claim(&s_busy);
}

int raw_request::answer(eurus_cmd_frame *f)
{
    u8 *p = f->m_frame;
    if (answer_command(p) == m_command + 1) {
        m_step = 0;
        memcpy_stub(m_data, p + 46, (u16)(le16(be16(p + 52)) + 12));
        g_gelic_irq->m_extra |= 0x80000000UL;
    }
    return m_step;
}

int raw_request::start()
{
    return g_eurus_dma->send(m_buffer, 1);
}
