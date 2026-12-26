#include "cellos_core.h"

int interrupt_priority(u32 irq);
void interrupt_end(u32 irq);
void interrupt_complete(u32 irq);
void interrupt_unmask(u32 irq);
void interrupt_mask(u32 irq);

bool register_ipi(short irq, u64 arg, u8 flag);
bool unregister_ipi(short irq);
bool register_handler(u32 irq, HandlerBase *h);
int unregister_handler(u32 irq);
u32 set_priority_ceiling(u32 prio, core_status *st);

HandlerBase::HandlerBase()
{
    m_irq = -1;
    m_masked = 1;
    m_prev = this;
    m_next = this;
    m_priority = 0;
    m_state = 0;
}

HandlerBase::~HandlerBase()
{
}

bool HandlerBase::unmask()
{
    if (m_irq < 0)
        return false;
    interrupt_unmask(m_irq);
    return true;
}

bool HandlerBase::mask()
{
    if (m_irq < 0)
        return false;
    interrupt_mask(m_irq);
    return true;
}

bool HandlerBase::attach_ipi(short irq, u64 arg, u8 flag)
{
    u32 s = nucleus_lock();
    if (m_irq < 0 && register_ipi(irq, arg, flag)) {
        m_irq = irq;
        if ((m_masked & 1) == 0)
            interrupt_unmask(irq);
        else
            interrupt_mask(irq);
        nucleus_unlock(s);
        return true;
    }
    nucleus_unlock(s);
    return false;
}

void HandlerBase::vfn8()
{
    u32 s = nucleus_lock();
    m_prev->m_next = m_next;
    m_next->m_prev = m_prev;
    set_priority_ceiling(0, 0);
    interrupt_complete(m_irq);
    m_state = 0;
    nucleus_unlock(s);
}

void HandlerBase::end()
{
    u32 s = nucleus_lock();
    m_prev->m_next = m_next;
    m_next->m_prev = m_prev;
    set_priority_ceiling(0, 0);
    interrupt_end(m_irq);
    nucleus_unlock(s);
}

bool HandlerBase::unregister()
{
    u32 s = nucleus_lock();
    bool rc = false;
    short irq = m_irq;
    if (irq >= 0) {
        u8 masked = m_masked & 1;
        m_irq = -1;
        if (masked)
            interrupt_unmask(irq);
        bool a = unregister_ipi(irq);
        bool b = unregister_handler(irq);
        if (a || b)
            rc = true;
    }
    nucleus_unlock(s);
    return rc;
}

bool HandlerBase::attach_both(short irq, u64 arg, u8 flag)
{
    u32 s = nucleus_lock();
    bool rc = false;
    if (m_irq < 0) {
        bool ipi = register_ipi(irq, arg, flag);
        rc = true;
        bool ok = enable(irq);
        if (ipi) {
            if (!ok) {
                unregister_ipi(irq);
                rc = false;
            }
        } else {
            unregister_handler(irq);
            rc = false;
        }
    }
    nucleus_unlock(s);
    return rc;
}

bool HandlerBase::enable(short irq)
{
    u32 s = nucleus_lock();
    bool rc = false;
    if (m_irq < 0 && register_handler(irq, this)) {
        m_priority = interrupt_priority(irq);
        m_irq = irq;
        rc = true;
        if ((m_masked & 1) == 0)
            interrupt_unmask(irq);
        else
            interrupt_mask(irq);
    }
    nucleus_unlock(s);
    return rc;
}
