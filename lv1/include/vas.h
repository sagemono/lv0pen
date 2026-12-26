#ifndef LV1_VAS_H
#define LV1_VAS_H

#include "memory_region.h"
#include "address_space.h"
#include "rw_spin_lock.h"

class spe_hw;
class region_attachment;

extern char g_memory_region_class[];

struct held {
    auto_release_object *m_ptr;

    held(auto_release_object *p) : m_ptr(0)
    {
        if (p != 0)
            p->add_ref();
        swap_pointer(&m_ptr, p);
    }
#ifdef VAS_HELD_FROM_REF
    held(const ref<auto_release_object> &r) : m_ptr(0)
    {
        auto_release_object *p = r.get();
        if (p != 0)
            p->add_ref();
        swap_pointer(&m_ptr, p);
    }
#endif
};

class attach_map : public so_hash {
public:
    u64 m_reserved;

#ifdef VAS_UNIT
    ~attach_map() { }
#else
    ~attach_map();
#endif
    addr_entry *find(u64 *key);
    long remove(u64 *key);
    long insert(u64 *key, ref<auto_release_object> *value);
    held get(u64 *key);
};

class vas : public lpar_object {
public:
    stockpile *m_pool;
    u64 m_lp_sizes;
    u64 m_group_mask;
    int m_lp_count;
    int m_htab_order;
#ifdef VAS_UNIT
    counted<address_space> m_space;
#else
    address_space *m_space;
#endif
    u64 m_cursor;
    unsigned char *m_owners;
    int m_state;
    attach_map m_attached;

    vas(u64 *status, lpar *p, int htab_order, int lp_count, u64 lp_sizes);
    ~vas();
    void stopped();

    u64 find_slot(u64 group, u64 mask, u64 value, u64 *v, bool *found);
    void detach(memory_region *r);
    void load_into(spe_hw *spe);
    void read_entries(u64 index, u64 *out);
    void invalidate(u64 vsid, u64 va, int page_shift, u64 size);
    region_attachment *attachment(u64 *status, u64 address);
    void sweep(rw_spin_lock::writer_lock *guard);
    bool is_mappable();
    u64 destruct();
    u64 put_entry(region_attachment *a, u64 address, int page_shift, u64 lp_bits,
                  u64 slot, u64 hi, u64 lo);
    u64 insert_entry(u64 group, u64 hi, u64 lo, u64 bolted, u64 mask, u64 *index, u64 *evicted);
    u64 write_entry(u64 index, u64 hi, u64 lo, u64 *old);
    void on_region(memory_region *r);

    static long create(lpar *p, int htab_order, int lp_count, u64 lp_sizes, vas **out);

    u64 htab_entries() const { return (1L << m_htab_order) / 16; }
#ifdef VAS_UNIT
    u64 *ptes() { return (u64 *)m_space.m_ptr->m_htab; }
#else
    u64 *ptes() { return (u64 *)m_space->m_htab; }
#endif
    int lp_index(u64 lo) { u64 b = ~lo & 0x7F000; return 51 - __builtin_clzl(b & -b); }
    int lp_shift(int i) { return (unsigned char)(m_lp_sizes >> ((7 - i) * 8)); }
    void invalidate_slot(u64 slot);
};

vas *current_vas();

#endif
