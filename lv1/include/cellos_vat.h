#ifndef LV1_CELLOS_VAT_H
#define LV1_CELLOS_VAT_H

#include "cellos_core.h"
#include "heap.h"

stockpile *core_page_pool();

static inline long cntlzd_long(u64 v)
{
    long n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(v));
    return n;
}

static inline int table_order()
{
    return (int)(64 + 10 - cntlzd_long(4096 / 1024 - 1));
}

class PageEntry {
public:
#ifdef CORE_VAT_UNIT
    PageEntry();
#elif defined(CORE_PAGE_TABLE_UNIT)
    PageEntry() { }
    void init();
#else
    PageEntry() { m_word = 0; }
    void init();
#endif
#ifdef CORE_PE_WIDE
    void change(u64 mask, u64 val);
#else
    void change(u32 mask, u32 val);
#endif
    void modify(u64 mask, u64 val);
    u64 hpte_v(u64 vsid, u64 va);
    u64 hpte_r();
    bool valid();
    void clear();
    void set_protection(u32 attr);
    void set(u32, u64 va, u64 ra, u8 shift, u32 attr);

    u32 m_word;
};

class TableBase {
public:
#ifdef CORE_VAT_UNIT
    TableBase() : m_count(0) { }
#endif
    virtual ~TableBase() { }
    u32 m_count;
    u32 *m_entries;
};

class L1Table : public TableBase {
public:
#ifdef CORE_VAT_UNIT
    L1Table() { m_entries = 0; }
#else
    L1Table() { m_count = 0; m_entries = 0; }
#endif
    virtual ~L1Table()
    {
        if (m_entries != 0) {
            int order = table_order();
            free_pages(core_page_pool(), (u64)m_entries, order);
        }
    }
#ifdef CORE_VAT_UNIT
    static u64 create();
#else
    static L1Table *create();
#endif
};

class L2Table : public TableBase {
public:
#ifdef CORE_VAT_UNIT
    L2Table() { m_entries = 0; }
#else
    L2Table() { m_count = 0; m_entries = 0; }
#endif
    virtual ~L2Table()
    {
        if (m_entries != 0) {
            int order = table_order();
            free_pages(core_page_pool(), (u64)m_entries, order);
        }
    }
    PageEntry *entry(u64 va) { return (PageEntry *)m_entries + ((va >> 12) & 0x3FF); }
};

class VirtualAddressTable {
public:
    VirtualAddressTable(u32 id, u8 shift);
    ~VirtualAddressTable() { clear(); }
#ifdef CORE_PAGE_TABLE_UNIT
    bool is_valid(u64 va);
    bool unmap(u64 va);
    void clear();
    bool map(u64 va, u64 ra, u32 attr);
    PageEntry *entry(u64 va);
    bool segment_used(u64 va);
#else
    int is_valid(u64 va);
    int unmap(u64 va);
    void clear();
    int map(u64 va, u64 ra, u32 attr);
    PageEntry *entry(u64 va);
    int segment_used(u64 va);
#endif

    L1Table *m_l1;
    u32 m_id;
    u8 m_shift;
};

class SegmentEntry {
public:
    void clear();
    void set(u64 va, u32 vsid_base, u64 ra, u8 cls, u32 flags);

    u64 m_esid;
    u64 m_vsid;
};

class SlbShadow {
public:
    void invalidate(u32 slot);
    SegmentEntry *get(u32 slot);
    void enter(u32 slot, SegmentEntry *e);

    u64 m_mask;
    SegmentEntry *m_slots[64];
};

extern SlbShadow g_slb_shadow;

class SegmentTable {
public:
    SegmentTable(u32 vsid_base, u8 cls);
    SegmentEntry *entry(u64 va);
#ifdef CORE_PAGE_TABLE_UNIT
    bool is_valid(u64 va);
    bool map(u64 va, u64 ra, u32 flags);
    bool unmap(u64 va);
#else
    int is_valid(u64 va);
    int map(u64 va, u64 ra, u32 flags);
    int unmap(u64 va);
#endif
    ~SegmentTable();

    SegmentEntry m_entries[16];
    u32 m_vsid_base;
    u8 m_class;
};

#endif
