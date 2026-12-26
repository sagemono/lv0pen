#define CORE_LINK_CTOR
#define CORE_VA_U64
#include "cellos_core.h"

AddressSpace *AddressProtectionDomain::getAddressSpace()
{
    return m_space;
}

AddressProtectionDomain *AddressProtectionDomain::next()
{
    return static_cast<AddressProtectionDomain *>(m_next);
}

u32 AddressProtectionDomain::attachAddressSpace(AddressSpace *as)
{
    u32 rc = 7;
    if (m_space != 0) {
        ux_printf("AddressProtectionDomain::attachAddressSpace : already attached AddressSpace object\n");
        return rc;
    }
    rc = 0;
    if (as != 0) {
        core_status st(0, 0);
        m_table = (PageTable *)std::malloc(sizeof(PageTable));
        rc = 6;
        if (m_table != 0) {
            new (m_table) PageTable;
            if (m_table->init(12, 0)) {
                m_space = as;
                rc = as->attach(this);
                if (rc == 0) {
                    u32 ok = 0;
                    return ok;
                }
            }
        }
    }
    return rc;
}

AddressProtectionDomain::AddressProtectionDomain(int)
    : m_table((PageTable *)-1), m_space(0), m_pages(0), m_mutex(1)
{
    m_lock_count = 0;
    CoreLink *l = this;
    l->m_prev = l;
    l->m_next = l;
}

void AddressProtectionDomain::activate()
{
    PageTable **cur = g_page_table_state.current;
    if (*cur != m_table) {
        __asm__ volatile("slbia");
        *cur = m_table;
    }
}

static inline ProtectionPage *first_page(ProtectionPage *head)
{
    return head->m_next;
}

AddressProtectionDomain::~AddressProtectionDomain()
{
    CORE_FATAL_WHILE(first_page(&m_pages) != &m_pages, 0x1A00719,
                     "AddressProtectionDomain::~AddressProtectionDomain: The target AddressProtectionDomain object still holds a ProtectionPage object.",
                     this);
    CORE_FATAL_WHILE(m_space != 0, 0x1A00701,
                     "AddressProtectionDomain::~AddressProtectionDomain: The AddressSpace object attached to the target AddressProtectionDomain exists.",
                     this);
}

__attribute__((used)) inline u32 AddressProtectionDomain::page_count()
{
    u8 old = set_dispatchable(0);
    u32 n = 0;
    m_mutex.lock();
    m_lock_count++;
    ProtectionPage *head = &m_pages;
    for (ProtectionPage *p = head->m_next; p != head; p = p->m_next)
        n++;
    if (--m_lock_count == 0)
        m_mutex.unlock();
    set_dispatchable(old);
    return n;
}

ProtectionPage *AddressProtectionDomain::find_page(u64 va)
{
    u8 old = set_dispatchable(0);
    m_mutex.lock();
    m_lock_count++;
    ProtectionPage *head = &m_pages;
    for (ProtectionPage *p = head->m_next; p != head; p = p->m_next) {
        u64 start = p->virtual_address();
        if (start <= va && va < start + p->size()) {
            if (--m_lock_count == 0)
                m_mutex.unlock();
            set_dispatchable(old);
            return p;
        }
    }
    if (--m_lock_count == 0)
        m_mutex.unlock();
    set_dispatchable(old);
    return 0;
}

u32 AddressProtectionDomain::unmap_range(u64 va, u64 size)
{
    u64 start = va & ~0xFFFUL;
    u64 end = (va + size + 0xFFF) & ~0xFFFUL;
    if (start >= end && end == 0 && size != 0)
        end = ~0UL;
    AddressSpace *as = m_space;
    u32 rc = 254;
    if (as == 0)
        return rc;
    CORE_LOCK(as->m_mutex, as->m_lock_count, rc);
    if (rc != 0)
        return rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc == 0) {
        for (; start < end; ) {
            ProtectionPage *p = find_page(start);
            if (p == 0) {
                ux_printf("AddressProtectionDomain::unmapPage : ProtectionPage (0x%08x) does not exist\n", start);
                CORE_UNLOCK(m_mutex, m_lock_count);
                rc = 9;
                goto out;
            }
            start += 0x1000;
            if (m_space->is_active(p)) {
                ux_printf("AddressProtectionDomain::unmapPage : ProtectionPage object which has ProtectionPage::ACTIVE exists\n");
                CORE_UNLOCK(m_mutex, m_lock_count);
                rc = 14;
                goto out;
            }
            m_table->unmap(p->virtual_address());
            p->unlink();
            delete p;
            rc = m_space->unmap_page_others(this, p);
            if (rc != 0) {
                CORE_UNLOCK(m_mutex, m_lock_count);
                goto out;
            }
        }
        CORE_UNLOCK(m_mutex, m_lock_count);
        rc = 0;
    }
out:
    CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
    return rc;
}

u32 AddressProtectionDomain::release_pages(ProtectionPage *list)
{
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0)
        return rc;
    ProtectionPage *p;
    while ((p = list->m_next) != list) {
        rc = m_space->unmap_page_others(this, p);
        if (rc != 0) {
            CORE_UNLOCK(m_mutex, m_lock_count);
            return rc;
        }
        p->unlink();
        m_table->unmap(p->virtual_address());
        delete p;
    }
    CORE_UNLOCK(m_mutex, m_lock_count);
    return 0;
}

u32 AddressProtectionDomain::insert_pages(ProtectionPage *list)
{
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0)
        return rc;
    ProtectionPage *pos;
    ProtectionPage *head = &m_pages;
    for (pos = head->m_next; pos != head; pos = pos->m_next) {
        if (pos->virtual_address() > ((ProtectionPage *)list->m_next)->virtual_address()) {
            for (ProtectionPage *p = list->m_next; p != list; p = list->m_next) {
                p->unlink();
                pos->insert_before(p);
            }
            CORE_UNLOCK(m_mutex, m_lock_count);
            return 0;
        }
    }
    for (ProtectionPage *p; (p = list->m_next) != list; ) {
        p->unlink();
        head->insert_before(p);
    }
    CORE_UNLOCK(m_mutex, m_lock_count);
    return 0;
}

long AddressProtectionDomain::map_range(u64 va, u64 ra, u64 size, u32 state, core_status *st)
{
    ProtectionPage mapped(0);
    long result = 0;
    u32 rc;
    if (size == 0)
        return result;
    u64 start = va & ~0xFFFUL;
    u64 end = (va + size + 0xFFF) & ~0xFFFUL;
    if (start >= end && end == 0)
        end = ~0UL;
    if ((va & 0xFFF) != 0 || (ra & 0xFFF) != 0) {
        CORE_MISUSE(0x1A0100D,
                    "AddressProtectionDomain::mapPage: The specified virtual address or real address is not aligned to the page size which the system defines.");
        result = -1;
        if (st != 0)
            st->set_code(17);
        return result;
    }
    AddressSpace *as = m_space;
    CORE_LOCK(as->m_mutex, as->m_lock_count, rc);
    if (rc != 0) {
        result = -1;
        st->set_code(rc);
        return result;
    }
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0) {
        CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
        st->set_code(rc);
        return -1;
    }
    u64 real = ra & ~0xFFFUL;
    for (; start < end; ) {
        u32 err;
        if (find_page(start) != 0) {
            err = 7;
            goto undo;
        }
        ProtectionPage *p = new (std::nothrow) ProtectionPage(start, 0x1000, real, 0);
        start += 0x1000;
        real += 0x1000;
        result = (long)p;
        if (p == 0) {
            err = 6;
            goto undo;
        }
        p->set_state(state);
        if (!m_table->map(p->virtual_address(), p->real_address(), p->state(), 0)) {
            err = 6;
            delete p;
            goto undo;
        }
        err = m_space->map_page_others(this, p);
        if (err != 0) {
            if (err != 6) {
                CORE_UNLOCK(m_mutex, m_lock_count);
                CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
                st->set_code(err);
                return -1;
            }
            goto undo;
        }
        mapped.insert_before(p);
        continue;
undo:
        rc = release_pages(&mapped);
        result = -1;
        st->set_code(rc != 0 ? rc : err);
        goto out;
    }
    st->set_code(insert_pages(&mapped));
out:
    CORE_UNLOCK(m_mutex, m_lock_count);
    CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
    return result;
}

u32 AddressProtectionDomain::unmapPage(ProtectionPage *page)
{
    ProtectionPage *p = find_page(page->virtual_address());
    if (p == 0) {
        ux_printf("AddressProtectionDomain::unmapPage : ProtectionPage (0x%08x) does not exist in APD(0x%016x)\n",
                  page->virtual_address(), this);
        return 9;
    }
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0)
        return rc;
    m_table->unmap(p->virtual_address());
    p->unlink();
    delete p;
    CORE_UNLOCK(m_mutex, m_lock_count);
    return 0;
}

ProtectionPage *AddressProtectionDomain::mapPage(ProtectionPage *page, core_status *st)
{
    u64 va = page->virtual_address();
    u64 ra = page->real_address();
    if (find_page(va) != 0) {
        ux_printf("AddressProtectionDomain::mapPage ProtectionPage (0x%08x) already exists\n", va);
        st->set_code(7);
        return (ProtectionPage *)-1;
    }
    u32 rc;
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0) {
        st->set_code(rc);
        return (ProtectionPage *)-1;
    }
    core_status unused(0, 0);
    ProtectionPage *result;
    ProtectionPage *p = new (std::nothrow) ProtectionPage(va, 0x1000, ra, 0);
    if (p == 0) {
        result = 0;
        st->set_code(6);
    } else {
        result = p;
        ProtectionPage *pos;
        ProtectionPage *head = &m_pages;
        for (pos = head->m_next; pos != head; pos = pos->m_next)
            if (va < pos->virtual_address())
                break;
        pos->insert_before(p);
        if (!m_table->map(p->virtual_address(), p->real_address(), p->state(), 0)) {
            result = (ProtectionPage *)-1;
            p->unlink();
            delete p;
            st->set_code(6);
        }
    }
    CORE_UNLOCK(m_mutex, m_lock_count);
    return result;
}

u32 AddressProtectionDomain::get_pages(ProtectionPage **pages, int *count, core_status *st)
{
    if (pages != 0) {
        u32 rc;
        CORE_LOCK(m_mutex, m_lock_count, rc);
        if (rc != 0) {
            st->set_code(rc);
            *count = 0;
            return page_count();
        }
        int n = 0;
        ProtectionPage *head = &m_pages;
        ProtectionPage *p = head->m_next;
        if (p != head && *count != 0) {
            u32 left = *count;
            do {
                pages[n++] = p;
                p = p->m_next;
                if (p == head)
                    break;
            } while (--left != 0);
        }
        CORE_UNLOCK(m_mutex, m_lock_count);
        st->set_code(0);
        *count = n;
        return page_count();
    }
    st->set_code(0);
    *count = 0;
    return page_count();
}

AddressSpace *AddressProtectionDomain::detachAddressSpace(core_status *st)
{
    AddressSpace *as = m_space;
    u32 rc;
    if (as == 0) {
        st->set_code(9);
        return (AddressSpace *)-1;
    }
    CORE_LOCK(as->m_mutex, as->m_lock_count, rc);
    if (rc != 0) {
        st->set_code(rc);
        return (AddressSpace *)-1;
    }
    CORE_LOCK(m_mutex, m_lock_count, rc);
    if (rc != 0) {
        CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
        st->set_code(rc);
        return (AddressSpace *)-1;
    }
    int n = page_count();
    ProtectionPage **pages = (ProtectionPage **)std::malloc(n * sizeof(ProtectionPage *));
    if (pages == 0) {
        CORE_UNLOCK(m_mutex, m_lock_count);
        CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
        st->set_code(6);
        return (AddressSpace *)-1;
    }
    core_status got(0, 0);
    int count = n;
    get_pages(pages, &count, &got);
    rc = got.code();
    if (rc == 0) {
        for (int i = 0; i < count; i++) {
            rc = unmapPage(pages[i]);
            if (rc != 0)
                break;
        }
    }
    if (rc != 0) {
        CORE_UNLOCK(m_mutex, m_lock_count);
        CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
        as = (AddressSpace *)-1;
        std::free(pages);
        st->set_code(rc);
        return as;
    }
    std::free(pages);
    if (m_table != 0) {
        delete m_table;
    }
    m_table = (PageTable *)-1;
    if (m_space->detach(this) != 0) {
        CORE_UNLOCK(m_mutex, m_lock_count);
        CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
        st->set_code(1);
        return (AddressSpace *)-1;
    }
    CORE_UNLOCK(m_mutex, m_lock_count);
    CORE_UNLOCK(m_space->m_mutex, m_space->m_lock_count);
    m_space = 0;
    st->set_code(0);
    return as;
}
