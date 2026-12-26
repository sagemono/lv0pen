#define CORE_VAT_UNIT
#define CORE_PE_WIDE
#include "cellos_core.h"
#include "cellos_vat.h"

VirtualAddressTable::VirtualAddressTable(u32 id, u8 shift)
{
    m_shift = shift;
    m_id = id;
    m_l1 = (L1Table *)-1;
}

static inline PageEntry *entry_of(VirtualAddressTable *v, u64 va)
{
    L1Table *l1 = v->m_l1;
    if (l1 == (L1Table *)-1 || va > 0x100000000UL)
        return (PageEntry *)-1;
    u32 l2 = l1->m_entries[(va >> 22) & 0x3FF];
    if (l2 == 0)
        return (PageEntry *)-1;
    return ((L2Table *)(u64)l2)->entry(va);
}

int VirtualAddressTable::is_valid(u64 va)
{
    L1Table *l1 = m_l1;
    bool out = l1 == (L1Table *)-1 || va > 0x100000000UL;
    if (out)
        return 0;
    u32 l2 = l1->m_entries[(va >> 22) & 0x3FF];
    if (l2 == 0)
        return 0;
    PageEntry *e = ((L2Table *)(u64)l2)->entry(va);
    if (e == (PageEntry *)-1)
        return 0;
    return e->valid();
}

u64 L1Table::create()
{
    L1Table *t = new (std::nothrow) L1Table;
    if (t == 0)
        return ~0UL;
    int order = table_order();
    t->m_entries = (u32 *)allocate_pages(core_page_pool(), order);
    if (t->m_entries == 0) {
        delete t;
        return ~0UL;
    }
    for (int i = 0; i < 1024; i++)
        t->m_entries[i] = 0;
    return (u64)t;
}

int VirtualAddressTable::unmap(u64 va)
{
    if (va > 0x100000000UL || m_l1 == (L1Table *)-1)
        return 0;
    u64 i = (va >> 22) & 0x3FF;
    switch (m_l1->m_entries[i]) {
    case 0:
        return 0;
    }
    L2Table *l2 = (L2Table *)(u64)m_l1->m_entries[i];
    PageEntry *e = l2->entry(va);
    if (e == (PageEntry *)-1 || !e->valid())
        return 0;
    e->clear();
    l2 = (L2Table *)(u64)m_l1->m_entries[i];
    if (--l2->m_count == 0) {
        m_l1->m_entries[i] = 0;
        delete l2;
        if (--m_l1->m_count == 0) {
            delete m_l1;
            m_l1 = (L1Table *)-1;
        }
    }
    return 1;
}

void VirtualAddressTable::clear()
{
    if (m_l1 == (L1Table *)-1)
        return;
    for (int i = 0; i < 1024; i++) {
        L2Table *l2 = (L2Table *)(u64)m_l1->m_entries[i];
        if (l2 != 0) {
            delete l2;
            if (--m_l1->m_count == 0) {
                delete m_l1;
                m_l1 = (L1Table *)-1;
            }
        }
    }
    delete m_l1;
    m_l1 = (L1Table *)-1;
}

static inline u64 create_l2(VirtualAddressTable *v)
{
    L2Table *t = new (std::nothrow) L2Table;
    if (t == 0)
        return ~0UL;
    t->m_entries = (u32 *)allocate_pages(core_page_pool(), table_order());
    if (t->m_entries == 0) {
        delete t;
        return ~0UL;
    }
    for (int k = 0; k < 1024; k++)
        new ((PageEntry *)t->m_entries + k) PageEntry;
    v->m_l1->m_count++;
    return (u64)t;
}

int VirtualAddressTable::map(u64 va, u64 ra, u32 attr)
{
    if (va > 0x100000000UL || ra > 0x4000000000000000UL)
        return 0;
    if (m_l1 == (L1Table *)-1) {
        m_l1 = (L1Table *)L1Table::create();
        if (m_l1 == (L1Table *)-1)
            return 0;
    }
    u64 i = (va >> 22) & 0x3FF;
    if (m_l1->m_entries[i] == 0) {
        L2Table *l2 = (L2Table *)create_l2(this);
        if (l2 == (L2Table *)-1)
            return 0;
        m_l1->m_entries[i] = (u32)(u64)l2;
    }
    PageEntry *e = entry_of(this, va);
    if (e->valid())
        return 0;
    ((L2Table *)(u64)m_l1->m_entries[i])->m_count++;
    e->set(m_id, va, ra, m_shift, attr);
    return 1;
}

PageEntry::PageEntry()
{
    m_word = 0;
}

inline __attribute__((used)) void PageEntry::change(u64 mask, u64 val)
{
    u32 w = m_word;
    if (mask & 0x40) {
        w &= ~2u;
        if (val & 0x40)
            w |= 2;
    }
    if (mask & 0x38) {
        w &= ~4u;
        if (val & 0x38)
            w |= 4;
    }
    if (mask & 1) {
        w &= ~1u;
        if (val & 1)
            w |= 1;
    }
    m_word = w;
}

static inline u32 with_memory_type(u32 w, u64 pa)
{
    switch (pa >> 38) {
    case 9:
        return w | 0xC0;
    case 10:
        return w | 0x80;
    case 8:
        return w | 0x40;
    }
    return w;
}

inline __attribute__((used)) void PageEntry::modify(u64 mask, u64 val)
{
    u32 w = m_word;
    if (mask & 3)
        w = (w & ~0x18u) | ((val << 3) & 0x18);
    if (mask & 4) {
        w &= ~0x20u;
        if (val & 4)
            w |= 0x20;
    }
    if ((mask & 0x3FFFFFFFFFFFF000UL) == 0x3FFFFFFFFFFFF000UL)
        w = with_memory_type((w & 0xFFF) | (u32)(val & 0xFFFFF000), val);
    m_word = w;
}

u64 PageEntry::hpte_v(u64 vsid, u64 va)
{
    u32 w = m_word;
    u64 v = (((vsid << 32) | va) >> 16) & ~0x7FUL;
    if (w & 2)
        v |= 64;
    if (w & 4)
        v |= 56;
    if (w & 1)
        v |= 1;
    return v;
}

u64 PageEntry::hpte_r()
{
    u32 w = m_word;
    u64 r = ((w >> 3) & 3) | (u64)(w & 0xFFFFF000);
    if (w & 0x20)
        r |= 4;
    switch (w & 0xC0) {
    case 0x80:
        return r | (640UL << 32);
    case 0xC0:
        return r | (576UL << 32);
    case 0x40:
        return r | (1UL << 41);
    }
    return r;
}

bool PageEntry::valid()
{
    return m_word & 1;
}

void PageEntry::clear()
{
    m_word = 0;
}

void PageEntry::set_protection(u32 attr)
{
    u32 w = m_word;
    if (!(w & 1))
        return;
    u32 a, b, c;
    if (attr & 8) {
        a = 16;
        b = 0;
    } else {
        a = 32;
        b = 8;
    }
    if (!(attr & 1)) {
        c = 0;
        if (attr & 2)
            c = 2;
    } else {
        c = 3;
        if (attr & 2)
            c = 2;
    }
    u32 prot = ((attr ^ 4) & 4) | a | (c | b);
    w = (w & ~0x18u) | ((prot << 3) & 0x18);
    w &= ~0x20u;
    if ((u64)prot & 4)
        w |= 0x20;
    w &= ~2u;
    if (attr & 0x1000)
        w |= 2;
    m_word = w;
}

void PageEntry::set(u32 vsid, u64 va, u64 ra, u8 shift, u32 attr)
{
    u64 pa = (ra & (~0UL << shift)) & 0x3FFFFFFFFFFFF000UL;
    change(0x79, ((((u64)vsid << 32) | (u32)va) >> 23 << 7) | 1);
    modify(0x3FFFFFFFFFFFF000UL, pa);
    set_protection(attr);
}
