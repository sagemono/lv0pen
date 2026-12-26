#define ADDRESS_SPACE_CTOR_INT
#define CORE_VA_U64
#include "cellos_core.h"

int AddressSpace::is_attached(AddressProtectionDomain *apd)
{
    if (apd == 0)
        return 0;
    return apd->getAddressSpace() == this;
}

AddressSpace::AddressSpace(int)
    : m_mutex(1), m_count(0), m_domains(0)
{
    m_lock_count = 0;
}

AddressSpace::~AddressSpace()
{
    CORE_FATAL_WHILE(m_count != 0, 0x1B00702,
                     "AddressSpace::~AddressSpace: There are any AddressProtectionDomain objects attaced to the target AddressSpace object.",
                     this);
}

u64 AddressSpace::translate(u64 va, core_status *st)
{
    u8 old = set_dispatchable(0);
    m_mutex.lock();
    m_lock_count++;
    if (m_domains.empty()) {
        if (--m_lock_count == 0)
            m_mutex.unlock();
        CORE_MISUSE(0x1B01B0C,
                    "There is no AddressProtectionDomain objects associated with the target AddressSpace object.");
        if (st != 0)
            st->set_code(17);
        set_dispatchable(old);
        return ~0UL;
    }
    u64 ra = ~0UL;
    AddressProtectionDomain *apd = m_domains.next();
    if (apd != &m_domains) {
        ProtectionPage *p = apd->find_page(va);
        if (p != 0)
            ra = p->real_address() + (va - p->virtual_address());
    }
    if (--m_lock_count == 0)
        m_mutex.unlock();
    if (st != 0)
        st->set_code(0);
    set_dispatchable(old);
    return ra;
}

u32 AddressSpace::unmap_page_others(AddressProtectionDomain *apd, ProtectionPage *page)
{
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0)
        return rc;
    AddressProtectionDomain *d = m_domains.next();
    for (int i = 0; i < m_count; i++) {
        if (d != apd) {
            rc = d->unmapPage(page);
            if (rc != 0) {
                CORE_UNLOCK(m_mutex, m_lock_count);
                return rc;
            }
        }
        d = d->next();
    }
    CORE_UNLOCK(m_mutex, m_lock_count);
    return 0;
}

u32 AddressSpace::map_page_others(AddressProtectionDomain *apd, ProtectionPage *page)
{
    core_status st(0, 0);
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0)
        return rc;
    AddressProtectionDomain *d = m_domains.next();
    int i;
    for (i = 0; i < m_count; i++) {
        if (d != apd) {
            ProtectionPage *p = d->mapPage(page, &st);
            if (p == (ProtectionPage *)-1)
                goto undo;
        }
        d = d->next();
    }
    CORE_UNLOCK(m_mutex, m_lock_count);
    return 0;
undo:
    d = m_domains.next();
    for (int j = i; j > 0; j--) {
        if (d != apd) {
            rc = d->unmapPage(page);
            bool failed = rc != 0;
            bool undo_failed = failed;
            if (undo_failed) {
                CORE_UNLOCK(m_mutex, m_lock_count);
                return rc;
            }
        }
    }
    CORE_UNLOCK(m_mutex, m_lock_count);
    return st.code();
}

bool AddressSpace::is_active(ProtectionPage *page)
{
    u8 old = set_dispatchable(0);
    m_mutex.lock();
    m_lock_count++;
    AddressProtectionDomain *d = m_domains.next();
    for (int i = 0; i < m_count; i++) {
        ProtectionPage *p = d->find_page(page->virtual_address());
        if (p->state() & ProtectionPage::ACTIVE) {
            if (--m_lock_count == 0)
                m_mutex.unlock();
            set_dispatchable(old);
            return true;
        }
        d = d->next();
    }
    if (--m_lock_count == 0)
        m_mutex.unlock();
    set_dispatchable(old);
    return false;
}

u32 AddressSpace::detach(AddressProtectionDomain *apd)
{
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0)
        return rc;
    CoreLink *prev = apd->m_prev;
    CoreLink *next = apd->m_next;
    m_count--;
    next->m_prev = prev;
    prev->m_next = next;
    CORE_UNLOCK(m_mutex, m_lock_count);
    return 0;
}

u32 AddressSpace::attach(AddressProtectionDomain *apd)
{
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0)
        return rc;
    core_status st(0, 0);
    AddressProtectionDomain *first = m_domains.next();
    if (first != &m_domains) {
        int n = first->page_count();
        ProtectionPage **pages = (ProtectionPage **)std::malloc(n * sizeof(ProtectionPage *));
        if (pages == (ProtectionPage **)-1) {
            CORE_UNLOCK(m_mutex, m_lock_count);
            std::free(pages);
            return 6;
        }
        int count = n;
        first->get_pages(pages, &count, &st);
        rc = st.code();
        if (rc != 0) {
            CORE_UNLOCK(m_mutex, m_lock_count);
            std::free(pages);
            return rc;
        }
        int i;
        for (i = 0; i < count; i++)
            if (apd->mapPage(pages[i], &st) == (ProtectionPage *)-1)
                break;
        if (i < count) {
            for (int j = 0; j < i; j++) {
                rc = apd->unmapPage(pages[j]);
                if (rc != 0) {
                    CORE_UNLOCK(m_mutex, m_lock_count);
                    std::free(pages);
                    return rc;
                }
            }
            CORE_UNLOCK(m_mutex, m_lock_count);
            std::free(pages);
            return 6;
        }
        std::free(pages);
    }
    CoreLink *link = apd;
    CoreLink *prev = m_domains.m_prev;
    link->m_next = &m_domains;
    link->m_prev = prev;
    m_count++;
    prev->m_next = link;
    m_domains.m_prev = link;
    CORE_UNLOCK(m_mutex, m_lock_count);
    return 0;
}
