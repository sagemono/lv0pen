#include "hvcall.h"
#include "section.h"
#include "event_port.h"
#include "ppe_context.h"
#include "cpu.h"
#include "cellos_std.h"
#include "vas.h"
#include "hvcall_record.h"

#define LV1_ILLEGAL_PARAMETER   (-17)
#define LV1_BUSY                (-9)
#define LV1_NO_PRIVILEGE        (-11)
#define LV1_ALIGNMENT_ERROR     (-23)
#define LV1_DENIED_BY_POLICY    (-8)
#define LV1_CONSTRAINT_NOT_SATISFIED (-5)
#define LV1_DUPLICATE_ENTRY_    (-7)

#define HTAB_ENTRY_LOCKED       0x00DC817DB6321201UL
#define HTAB_ENTRY_MISALIGNED   0x00DC817DB6321202UL
#define SEGMENT_GOING           0x997997D2B58E3C01UL
#define SEGMENT_BOUNDS          0x997997D2B58E3C02UL
#define SEGMENT_GONE            0x997997D2B58E3C03UL

void sub_2C5190(lpar_ppe *ppe, address_space *as);

static inline u64 *hv_out() { return &t_context_data.m_r1280[9]; }

static inline vas *find_vas(u64 id)
{
    if (__builtin_expect(id == 0, 0))
        return current_vas();
    lpar_object *o = find_object(id);
    if (o != 0 && o->m_class == g_memory_region_class)
        return (vas *)o;
    return 0;
}

template <u64 OWN, u64 OWN_STATUS>
static inline u64 entry_status(u64 r)
{
    switch (r) {
    case 0:
        return 0;
    case 1:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case OWN:
        return OWN_STATUS;
    case HTAB_ENTRY_LOCKED:
        return LV1_STATUS(8, LV1_NO_ENTRY);
    case HTAB_ENTRY_MISALIGNED:
        return LV1_STATUS(8, LV1_ALIGNMENT_ERROR);
    case SEGMENT_GOING:
    case SEGMENT_GONE:
        return LV1_STATUS(0, LV1_CONSTRAINT_NOT_SATISFIED);
    case SEGMENT_BOUNDS:
        return LV1_STATUS(8, LV1_CONSTRAINT_NOT_SATISFIED);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

static inline bool bad_pte_lo(u64 lo)
{
    return (lo & 0xC000000000000C00UL) != 0;
}

static inline bool va_too_wide(u64 avpn)
{
    return 64 - __builtin_clzl(avpn) + 15 >= virtual_address_bits();
}

long lv1_insert_htab_entry(u64 vas_id, u64 group, u64 hi, u64 lo, u64 bolted, u64 mask)
{
    hvcall_gate gate;
    vas *v = find_vas(vas_id);
    if (v == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect((group & 7) != 0, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(group >= v->htab_entries(), 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(bad_pte_lo(lo), 0))
        return LV1_STATUS(8, LV1_ILLEGAL_PARAMETER);
    u64 avpn = hi & ~0x7FUL;
    if (__builtin_expect(avpn != 0, 1) && __builtin_expect(va_too_wide(avpn), 0))
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
    u64 r = v->insert_entry(group, hi, lo, bolted, mask, &hv_out()[0], &hv_out()[1]);
    return entry_status<3, LV1_STATUS(4, LV1_NO_ENTRY)>(r);
}

long lv1_construct_virtual_address_space(u64 htab_order, u64 count, u64 sizes)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    if (htab_order > 20)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    if ((u64)(long)max_large_page_sizes() < count)
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (count > 0x7FFFFFFF || !valid_large_page_sizes(count, sizes))
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
    u64 order = htab_order > 18 ? htab_order : 18;
    u64 status = 0;
    vas *v = new (std::nothrow) vas(&status, p, order, count, sizes);
    if (v == 0 || status != 0)
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    partition_object_publish(v);
    hv_out()[0] = v->m_entry.m_id;
    hv_out()[1] = 1UL << v->m_htab_order;
    return 0;
}

long lv1_destruct_virtual_address_space(u64 vas_id)
{
    hvcall_gate gate;
    lpar_object *o = find_object(vas_id);
    if (o == 0 || o->m_class != g_memory_region_class)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    vas *v = (vas *)o;
    if (v == current_vas())
        sub_2C5190(t_context_data.m_owner, lv1_address_space());
    u64 r = v->destruct();
    if (r == 2)
        return LV1_STATUS(0, LV1_BUSY);
    if (r == 7)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (r != 0)
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    lpar_ppe *ppe = t_context_data.m_owner;
    if ((void *)ppe->m_space == (void *)v->m_space)
        sub_2C5190(ppe, lv1_address_space());
    partition_object_unpublish(v);
    return 0;
}

long lv1_read_htab_entries(u64 vas_id, u64 index)
{
    hvcall_gate gate;
    vas *v = find_vas(vas_id);
    if (v == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (v->htab_entries() < index + 4)
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    v->read_entries(index, hv_out());
    return 0;
}

long lv1_invalidate_htab_entries(u64 vas_id, u64 va, u64 a, u64 b, u64 page_shift)
{
    hvcall_gate gate;
    vas *v = find_vas(vas_id);
    if (v == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (va != 0 && va_too_wide(va))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    u64 mask = (1UL << page_shift) - 1;
    if ((b & mask) != 0)
        return LV1_STATUS(0x18, LV1_ILLEGAL_PARAMETER);
    if ((mask & a) != 0)
        return LV1_STATUS(0x14, LV1_ILLEGAL_PARAMETER);
    if (page_shift != 12) {
        int n = v->m_lp_count;
        int i;
        for (i = 0; i < n; i++)
            if (page_shift == (unsigned char)(v->m_lp_sizes >> (56 - 8 * i)))
                break;
        if (i == n)
            return LV1_STATUS(0x10, LV1_ILLEGAL_PARAMETER);
    }
    v->invalidate(va, a, page_shift, b);
    return 0;
}

long lv1_write_htab_entry(u64 vas_id, u64 index, u64 hi, u64 lo)
{
    hvcall_gate gate;
    u64 old[3];
    vas *v = find_vas(vas_id);
    if (v == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(index >= v->htab_entries(), 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(bad_pte_lo(lo), 0)
        || (__builtin_expect((~(u32)lo & 0x7F000) == 0, 0)
            && __builtin_expect((hi & 4) != 0, 0)))
        return LV1_STATUS(8, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(va_too_wide(hi & ~0x7FUL), 0))
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
    u64 r = v->write_entry(index, hi, lo, old);
    return entry_status<4, LV1_STATUS(0, LV1_DUPLICATE_ENTRY_)>(r);
}

HVCALL_RECORD(g_hvcall_2, 2, lv1_construct_virtual_address_space);
HVCALL_RECORD(g_hvcall_10, 10, lv1_destruct_virtual_address_space);
HVCALL_RECORD(g_hvcall_158, 158, lv1_insert_htab_entry);
HVCALL_RECORD(g_hvcall_1, 1, lv1_write_htab_entry);
HVCALL_RECORD(g_hvcall_3, 3, lv1_invalidate_htab_entries);
HVCALL_RECORD(g_hvcall_95, 95, lv1_read_htab_entries);
