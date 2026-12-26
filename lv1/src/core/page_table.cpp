#define CORE_PE_WIDE
#define CORE_PAGE_TABLE_UNIT
#include "cellos_vat.h"

void htab_insert(u64 group, u64 v, u64 r, u64 *old1, u64 *old2, u64 *old3);
void core_panic();

u32 lowest_bit(u64 v);

static inline bool in_range(PageTable *pt, u64 va)
{
    if (!pt->m_ready || va > 0xFFFFFFFFUL)
        return false;
    if (pt->m_low) {
        if (va > 0x7FFFFFFFUL)
            return false;
    } else if (va - 0x80000000UL > 0x7FFFFFFFUL)
        return false;
    return true;
}

static inline u64 htab_group(u64 va, u8 shift)
{
    return ((va >> shift) << (shift - 12)) & 0x7FF;
}

PageTable::PageTable()
{
    m_vdid = ~0u;
    m_shift = 12;
    m_segments = 0;
    m_vat = 0;
    m_ready = 0;
    m_low = 0;
}

void PageTable::flush_entry(u64 va, PageEntry *e)
{
    if (((e->hpte_v(m_vdid, va) >> 3) & 7) == 0)
        return;
    u64 v = e->hpte_v(m_vdid, va);
    u64 r = e->hpte_r();
    PageEntry tmp;
    tmp.change(~0UL, v);
    tmp.modify(~0UL, r);
    tmp.change(1, 0);
    tmp.change(56, 0);
    u8 shift = m_shift;
    u64 old1, old2, old3;
    htab_insert(htab_group(va, shift), tmp.hpte_v(m_vdid, va), tmp.hpte_r(), &old1, &old2, &old3);
    e->change(56, 0);
}

SegmentEntry *PageTable::segment(u64 va)
{
    if (!in_range(this, va))
        return (SegmentEntry *)-1;
    return m_segments->entry(va);
}

bool PageTable::init(int bits, int low)
{
    if (bits != 12)
        return false;
    m_shift = bits;
    m_low = low;
    m_vdid = g_page_table_state.allocate(this);
    if (m_vdid == ~0u)
        return false;
    SegmentTable *st = new (std::nothrow) SegmentTable(m_vdid, m_shift);
    if (st == 0)
        return false;
    m_segments = st;
    VirtualAddressTable *vat = new (std::nothrow) VirtualAddressTable(m_vdid, m_shift);
    if (vat == 0)
        return false;
    m_ready = 1;
    m_vat = vat;
    return true;
}

PageTable::~PageTable()
{
    if (m_vdid != ~0u)
        g_page_table_state.release(m_vdid);
    if (m_segments != 0) {
        delete m_segments;
        m_segments = 0;
    }
    if (m_vat != 0) {
        delete m_vat;
        m_vat = 0;
    }
    m_ready = 0;
}

bool PageTable::load_segment(u64 va)
{
    u32 va32 = va;
    if (!in_range(this, va))
        return false;
    SegmentEntry *e = m_segments->entry(va);
    if (e != (SegmentEntry *)-1 && ((e->m_esid >> 27) & 1) == 1) {
        g_slb_shadow.enter(va32 >> 28, e);
        return true;
    }
    return false;
}

void PageTable::insert_entry(u64 va, PageEntry *e)
{
    u8 shift = m_shift;
    u64 old1, old2, old3;
    htab_insert(htab_group(va, shift), e->hpte_v(m_vdid, va), e->hpte_r(), &old1, &old2, &old3);
    e->change(56, 8);
    if (!((u32)old2 & 1))
        return;
    u64 avpn = old2 >> 7;
    u32 vdid = VdidTable::vdid_of(avpn);
    PageTable *vd = g_page_table_state.get(vdid);
    u64 old_va = ((avpn << 23) | (old1 << 12 & 0x7FF000)) & 0xFFFFFFFFUL;
    PageEntry *pe = (PageEntry *)-1;
    if (in_range(vd, old_va))
        pe = vd->m_vat->entry(old_va);
    if (pe == (PageEntry *)-1) {
        ux_printf("virtualAddress = %p\n", va);
        ux_printf("vdid_ = %d, vd = %p\n", m_vdid, this);
        ux_printf("vdid = %d, old vd = %p\n", vdid, vd);
        ux_printf("old_vatce_1 = %p, old_vatce_2 = %p, old_vatce_3 = %p\n", old1, old2, old3);
        ux_printf("old_avpn = %p, old_virtual_address = %p\n", avpn, old_va);
        core_panic();
    }
    pe->change(56, 0);
}

bool PageTable::load_page(u64 va)
{
    if (in_range(this, va)) {
        PageEntry *e = m_vat->entry(va);
        if (e != (PageEntry *)-1 && e->valid()) {
            insert_entry(va, e);
            return true;
        }
    }
    return false;
}

bool PageTable::unmap(u64 va)
{
    if (!in_range(this, va))
        return false;
    PageEntry *e = m_vat->entry(va);
    if (e != (PageEntry *)-1 && e->valid()) {
        flush_entry(va, e);
        if (m_vat->unmap(va) && !m_vat->segment_used(va)) {
            if (*g_page_table_state.current == this)
                g_slb_shadow.invalidate((u32)va >> 28);
            m_segments->unmap(va);
        }
        return true;
    }
    return false;
}

bool PageTable::enter(u64 va, u64 ra, u32 attr)
{
    if (!in_range(this, va) || ra > 0x4000000000000000UL)
        return false;
    if (!m_segments->is_valid(va) && !m_segments->map(va, va, m_low == 0 ? 0xC00 : 0x400))
        return false;
    VdidTable *vt = &g_page_table_state;
    if (*vt->current == this) {
        SegmentEntry *cur = g_slb_shadow.get((u32)va >> 28);
        SegmentEntry *e = m_segments->entry(va);
        if (cur != e)
            g_slb_shadow.enter((u32)va >> 28, e);
    }
    if (!m_vat->is_valid(va)) {
        if (m_vat->map(va, ra, m_low && (attr & 2) ? attr & ~3u : attr))
            return true;
    }
    if (!m_vat->segment_used(va)) {
        if (*vt->current == this)
            g_slb_shadow.invalidate((u32)va >> 28);
        m_segments->unmap(va);
    }
    return false;
}

int PageTable::map(u64 va, u64 ra, u32 attr, bool insert)
{
    int ok = enter(va, ra, attr);
    if (!ok || !insert)
        return ok;
    insert_entry(va, m_vat->entry(va));
    return ok;
}

u32 VdidTable::vdid_of(u64 avpn)
{
    if (avpn > 0x0200000000000000UL || (avpn >> 9) > 1024)
        return ~0u;
    return avpn >> 9;
}

u32 VdidTable::allocate(PageTable *pt)
{
    for (; m_hint < 16; m_hint++) {
        if (m_used[m_hint] != ~0UL) {
            u8 bit = lowest_bit(~m_used[m_hint]);
            m_used[m_hint] |= (long)(1 << bit);
            u32 id = m_hint * 64 + bit;
            m_tables[id] = pt;
            return id;
        }
    }
    return ~0u;
}

PageTable *VdidTable::get(u32 vdid)
{
    if (vdid > 1023)
        return (PageTable *)-1;
    return m_tables[vdid];
}

void VdidTable::release(u32 vdid)
{
    u32 w = vdid >> 6;
    if (vdid > 1023)
        return;
    m_used[w] &= (long)~(1 << (vdid & 63));
    if (m_hint > w)
        m_hint = w;
    m_tables[vdid] = (PageTable *)-1;
}
