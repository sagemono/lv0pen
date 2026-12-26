#include "rsx_driver.h"

#define RSX_FILE "object/hash_table.cc"

u32 sub_211630(rsx_memory *m, u32 offset);

static inline void ramht_clear(u32 off)
{
    *(volatile u32 *)((u64)off + (u64)g_rsx_ramin.base) &= 0;
}

static inline void ramht_write(u32 off, u32 v)
{
    volatile u32 *p = (volatile u32 *)((u64)off + (u64)g_rsx_ramin.base);
    *p = (*p & 0) | v;
}

template <int LO, int W> static inline void ramht_set(volatile u32 *p, u32 v)
{
    union {
        u32 raw;
        rsx_bits<LO, W> b;
    } u;
    u.raw = *p;
    u.b.f = v;
    *p = u.raw;
}

static inline u32 ramht_hash(u32 handle, u32 channel)
{
    return (handle & 0x7FF) ^ (handle >> 22) ^ ((handle >> 11) & 0x7FF) ^ ((channel << 7) & 0x780);
}

void hash_table::clear()
{
    for (u32 i = 0; i < m_size; i += 4)
        *(u32 *)(m_base + i) = 0;
    rsx_set<4, 5>(0x2210, 0);
    rsx_set<16, 2>(0x2210, 0);
    rsx_set<24, 3>(0x2210, 0);
    m_base = 0;
    m_offset = 0;
    m_region = 0;
}

void hash_table::remove(u32 channel, u32 handle)
{
    RSX_ASSERT(channel < rsx_get_device()->m_channel_ids->count(), 123);
    u32 h = ramht_hash(handle, channel) * 8;
    ramht_clear(h + m_offset);
    volatile u32 *e = (volatile u32 *)(g_rsx_ramin.base + (u32)(h + m_offset));
    ramht_set<0, 20>(&e[1], 0);
    e = (volatile u32 *)(g_rsx_ramin.base + (u32)(h + m_offset));
    ramht_set<23, 9>(&e[1], 0xFF);
}

void hash_table::add(u32 channel, u32 handle, u32 instance, u32 engine)
{
    RSX_ASSERT(channel < rsx_get_device()->m_channel_ids->count(), 96);
    u32 h = ramht_hash(handle, channel);
    volatile u32 *e;
    switch (engine) {
    case 1:
        e = (volatile u32 *)(g_rsx_ramin.base + (u32)(h * 8 + m_offset));
        ramht_set<20, 3>(&e[1], 1);
        break;
    case 2:
        e = (volatile u32 *)(g_rsx_ramin.base + (u32)(h * 8 + m_offset));
        ramht_set<20, 3>(&e[1], 0);
        break;
    default:
        RSX_ASSERT(0, 112);
    }
    ramht_write(h + m_offset, handle);
    u32 off = m_offset;
    u32 inst = sub_211630(rsx_get_device()->m_memory, instance) & 0xFFFFF;
    e = (volatile u32 *)(g_rsx_ramin.base + (u32)(off + h * 8));
    ramht_set<0, 20>(&e[1], inst);
    e = (volatile u32 *)(g_rsx_ramin.base + (u32)(h * 8 + m_offset));
    ramht_set<23, 9>(&e[1], channel);
}

void hash_table::init()
{
    m_entries = 4096;
    m_size = 0x8000;
    m_base = rsx_get_device()->m_memory->region_base(2);
    m_region = rsx_get_device()->m_memory->region_size(2);
    m_offset = rsx_get_device()->m_memory->offset(m_base);
    RSX_ASSERT(m_region >= m_size, 46);
    RSX_ASSERT((m_base & 0xFFF) == 0, 47);
    for (u32 i = 0; i < m_size; i += 4)
        *(u32 *)(m_base + i) = 0;
    rsx_set<4, 5>(0x2210, m_offset >> 12);
    rsx_set<16, 2>(0x2210, 2);
    rsx_set<24, 3>(0x2210, 0);
}
