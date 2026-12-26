#include "logical_spe.h"

spe_irq_source::spe_irq_source(spe_shadow *s, u64 cls)
{
    m_shadow = s;
    m_pending = false;
    m_class = cls;
    m_mask = 0;
}
