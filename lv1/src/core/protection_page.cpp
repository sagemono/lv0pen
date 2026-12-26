#define CORE_VA_U64
#include "cellos_core.h"

static inline long page_shift_of(u64 size)
{
    long n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(size - 1));
    return 64 - n;
}

ProtectionPage::ProtectionPage(int)
{
    m_real = ~0UL;
    m_virtual = ~0u;
    m_shift = 0;
    m_prev = this;
    m_next = this;
    m_state = 0;
}

ProtectionPage::~ProtectionPage()
{
}

u64 ProtectionPage::virtual_address()
{
    return m_virtual;
}

u64 ProtectionPage::real_address()
{
    return m_real;
}

void ProtectionPage::set_state(u32 s)
{
    m_state = s;
}

u32 ProtectionPage::state()
{
    return m_state;
}

u64 ProtectionPage::size()
{
    return 1UL << m_shift;
}

void ProtectionPage::insert_before(ProtectionPage *p)
{
    ProtectionPage *prev = m_prev;
    p->m_prev = m_prev;
    m_prev = p;
    prev->m_next = p;
    p->m_next = this;
}

void ProtectionPage::unlink()
{
    ptr32<ProtectionPage> prev = m_prev;
    prev->m_next = m_next;
    ProtectionPage *next = m_next;
    m_next = this;
    next->m_prev = prev;
    m_prev = this;
}

ProtectionPage::ProtectionPage(u32 va, u64 size, u64 ra, int)
{
    m_real = ra;
    m_state = 0;
    m_virtual = va;
    m_shift = page_shift_of(size);
    m_next = this;
    m_prev = this;
}
