#define IO_IRQ_OUTLET_DTOR
#include "logical_spe.h"

spe_irq_outlet::~spe_irq_outlet()
{
    if (m_source != 0)
        m_source->release();
}

spe_irq_outlet::spe_irq_outlet(u64 *status, lpar *l, spe_irq_source *src)
    : io_irq_outlet(status, l, g_io_irq_owner)
{
    m_source = src;
    if (src != 0)
        src->add_ref();
    src->attach_outlet(this);
}
