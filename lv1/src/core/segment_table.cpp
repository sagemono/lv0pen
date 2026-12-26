#include "cellos_vat.h"

SlbShadow g_slb_shadow;

static inline u64 slb_rb(SegmentEntry *e)
{
    return (e->m_esid & ~0xFFFFFFFUL) | ((e->m_vsid << 20) & 0x8000000);
}

void SlbShadow::invalidate(u32 slot)
{
    int bit = 1 << slot;
    if (slot > 64)
        return;
    u64 keep = ~bit;
    u64 mask = m_mask;
    if (mask & bit) {
        SegmentEntry *e = m_slots[slot];
        m_slots[slot] = (SegmentEntry *)-1;
        u64 rb = slb_rb(e);
        m_mask = mask & keep;
        __asm__ volatile("slbie %0" : : "r"(rb) : "memory");
    }
}

SegmentEntry *SlbShadow::get(u32 slot)
{
    if (slot > 64)
        return (SegmentEntry *)-1;
    return m_slots[slot];
}

void slb_init()
{
    SlbShadow *s = &g_slb_shadow;
    s->m_mask = 0;
    ux_memset(s->m_slots, 0xFF, sizeof s->m_slots);
    __asm__ volatile("slbia" : : : "memory");
}

u64 update_bits(u64 *p, u64 mask, u64 val);

void SlbShadow::enter(u32 slot, SegmentEntry *e)
{
    int bit = 1 << slot;
    if (slot > 64)
        return;
    u64 keep = ~bit;
    u64 mask = m_mask;
    if (mask & bit) {
        SegmentEntry *old = m_slots[slot];
        m_slots[slot] = (SegmentEntry *)-1;
        u64 rb = slb_rb(old);
        m_mask = mask & keep;
        __asm__ volatile("slbie %0" : : "r"(rb) : "memory");
    }
    update_bits(&e->m_esid, 0xFFF, slot);
    u64 vsid = e->m_vsid;
    u64 esid = e->m_esid;
    m_mask |= bit;
    m_slots[slot] = e;
    __asm__ volatile("slbmte %0,%1" : : "r"(vsid), "r"(esid) : "memory");
}

SegmentTable::SegmentTable(u32 vsid_base, u8 cls)
{
    SegmentEntry *e = m_entries;
    for (int i = 0; i < 16; i++) {
        e->m_esid = 0;
        e->m_vsid = 0;
        e++;
    }
    m_vsid_base = vsid_base;
    m_class = cls;
}

SegmentEntry *SegmentTable::entry(u64 va)
{
    if (va > 0x100000000UL)
        return (SegmentEntry *)-1;
    return &m_entries[(va >> 28) & 0xF];
}

int SegmentTable::is_valid(u64 va)
{
    SegmentEntry *e = &m_entries[(va >> 28) & 0xF];
    if (va > 0x100000000UL || e == (SegmentEntry *)-1)
        return 0;
    return (e->m_esid >> 27) & 1;
}

int SegmentTable::map(u64 va, u64 ra, u32 flags)
{
    if (va > 0x100000000UL || ra > 0x100000000UL)
        return 0;
    m_entries[(va >> 28) & 0xF].set(va, m_vsid_base, ra, m_class, flags);
    return 1;
}

int SegmentTable::unmap(u64 va)
{
    if (va > 0x100000000UL)
        return 0;
    SegmentEntry *e = &m_entries[(va >> 28) & 0xF];
    if (((e->m_esid << 36) >> 63) == 1) {
        e->clear();
        return 1;
    }
    return 0;
}

SegmentTable::~SegmentTable()
{
}

u64 update_bits(u64 *p, u64 mask, u64 val)
{
    u64 v = (*p & ~mask) | (mask & val);
    *p = v;
    return v;
}

void SegmentEntry::clear()
{
    m_esid = 0;
    m_vsid = 0;
}

void SegmentEntry::set(u64 va, u32 vsid_base, u64 ra, u8, u32 flags)
{
    u64 vsid = ((u64)(u32)(vsid_base << 4) + ((ra >> 28) & 0xFFFFFFFFFUL)) << 12;
    m_vsid = ((vsid | (m_vsid & 0xEBF)) & ~0xE80UL) | (flags & 0xE80);
    m_esid = (m_esid & 0x7FFFFFF) | (va & ~0xFFFFFFFUL) | 0x08000000;
}
