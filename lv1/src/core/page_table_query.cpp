#include "cellos_vat.h"

int current_load_segment(u64 va)
{
    PageTable *t = *g_page_table_state.current;
    if (t == (PageTable *)-1)
        return 0;
    return t->load_segment(va);
}

int current_load_page(u64 va)
{
    PageTable *t = *g_page_table_state.current;
    if (t == (PageTable *)-1)
        return 0;
    return t->load_page(va);
}

PageEntry *VirtualAddressTable::entry(u64 va)
{
    L1Table *l1 = m_l1;
    bool invalid = l1 == (L1Table *)-1 || va > 0x100000000UL;
    if (invalid)
        return (PageEntry *)-1;
    u32 l2 = l1->m_entries[(va >> 22) & 0x3FF];
    if (l2 == 0)
        return (PageEntry *)-1;
    return ((L2Table *)(u64)l2)->entry(va);
}

int VirtualAddressTable::segment_used(u64 va)
{
    u32 *l1 = m_l1->m_entries;
    u32 first = (va >> 22) & 0x3C0;
    for (u32 i = 0; i < 64; i++)
        if (l1[first + i] != 0)
            return 1;
    return 0;
}
