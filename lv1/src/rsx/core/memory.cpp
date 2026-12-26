#include "rsx_driver.h"
#include "driver_api.h"
#include "heap.h"

#define RSX_FILE "core/memory.cc"

struct rsx_region_desc {
    u32 kind;
    u64 where;
    u64 offset;
    u64 size;
};
extern u32 g_rsx_region_count;
extern rsx_region_desc g_rsx_regions[];

rsx_memory *g_rsx_memory;

static inline u32 popcount64(u64 v)
{
    u32 n = 0;
    for (int i = 0; i < 64; i++)
        n += (v >> i) & 1;
    return n;
}
static inline u32 lowest_bit(u64 v)
{
    for (u32 i = 0; i < 64; i++)
        if ((v >> i) & 1)
            return i;
    return 0;
}

rsx_mem_region *rsx_memory::find(u32 handle)
{
    u32 i = handle ^ 0x5A5A5A5A;
    if (i <= 15)
        return m_regions[i];
    return 0;
}

u64 rsx_memory::units(u64 n)
{
    return n >> 4;
}

static inline u32 rsx_region_find(int kind)
{
    for (u32 i = 0; i < g_rsx_region_count; i++)
        if (g_rsx_regions[i].kind == (u32)kind)
            return i;
    return -1;
}

u64 rsx_memory::region(int kind, u64 *base, u64 *size)
{
    if (g_rsx_region_count == 0)
        return RSX_ST_ILLEGAL;
    int i = rsx_region_find(kind);
    if (i == -1)
        return RSX_ST_ILLEGAL;
    rsx_region_desc *d = &g_rsx_regions[(u32)i];
    u64 b;
    switch (d->where) {
    case 14:
        *base = m_vram_base + m_vram_size - d->offset;
        *size = d->size;
        return 0;
    case 15:
        b = m_ioif_base;
        break;
    case 13:
        b = m_vram_base;
        break;
    default:
        RSX_ASSERT(0, 510);
    }
    *base = b + d->offset;
    *size = d->size;
    return 0;
}

u64 rsx_memory::region_size(int kind)
{
    u64 base, size;
    RSX_ASSERT(region(kind, &base, &size) == 0, 548);
    return size;
}

u64 rsx_memory::region_base(int kind)
{
    u64 base, size;
    RSX_ASSERT(region(kind, &base, &size) == 0, 533);
    return base;
}

rsx_memory::~rsx_memory()
{
    for (u32 i = 0; i < 16; i++) {
        if (m_regions[i]) {
            operator delete(m_regions[i]);
            m_regions[i] = 0;
        }
    }
    if (m_context_map) {
        delete m_context_map;
        m_context_map = 0;
    }
    if (m_object_map) {
        delete m_object_map;
        m_object_map = 0;
    }
    if (m_dma_map) {
        delete m_dma_map;
        m_dma_map = 0;
    }
    if (m_zcull_map) {
        delete m_zcull_map;
        m_zcull_map = 0;
    }
    if (m_tile_map) {
        delete m_tile_map;
        m_tile_map = 0;
    }
    if (m_c_map) {
        delete m_c_map;
        m_c_map = 0;
    }
    if (m_b_map) {
        delete m_b_map;
        m_b_map = 0;
    }
    if (m_io_map) {
        delete m_io_map;
        m_io_map = 0;
    }
    if (m_vram_map) {
        delete m_vram_map;
        m_vram_map = 0;
    }
    unmap_partition_physical(m_lpar, m_vram);
    unmap_partition_physical(m_lpar, m_pages_mapped);
    unmap_partition_physical(m_lpar, m_io_mapped);
    free_page_range(m_pool, m_pages, m_pages + 0xC000);
    m_pages = 0;
}

void rsx_memory::destroy(u64)
{
    rsx_memory *m = g_rsx_memory;
    if (m) {
        delete m;
        g_rsx_memory = 0;
    }
}

rsx_memory::rsx_memory(u64 lpar, u64 vram_base, u64 vram_size, u64 ioif_base, u32 tile_base,
                       u32 tiles, u32 zcull_base, u32 zculls, u32 b_base, u32 b_count,
                       u64 *status)
{
    stockpile *pool = t_page_pool;
    m_tile_base = tile_base;
    m_tile_count = tiles;
    m_zcull_base = zcull_base;
    m_lpar = lpar;
    m_pool = pool;
    g_rsx_memory = this;
    m_vram_base = vram_base;
    m_vram_size = vram_size;
    m_b_base = b_base;
    m_ioif_base = ioif_base;
    m_zcull_count = zculls;
    m_b_count = b_count;

    m_pages = (u64)allocate_pages(pool, 16);
    RSX_ASSERT(m_pages != 0, 138);
    free_page_range(m_pool, m_pages + 0xC000, m_pages + 0x10000);
    m_pages_size = region_size(11);
    RSX_ASSERT(m_pages_size > 0x9000, 142);
    m_io_size = region_size(10);
    m_io_base = region_base(10);
    m_io_unit = 0x10000;
    m_vram_reserved = 0x200000;

    *status = map_partition_physical(m_lpar, m_vram_base, 20, m_vram_size - 0x200000, &m_vram);
    if (*status != 0)
        return;
    *status = map_partition_physical(m_lpar, m_pages, 12, m_pages_size, &m_pages_mapped);
    if (*status != 0)
        return;
    *status = map_partition_physical(m_lpar, m_io_base, 12, m_io_size, &m_io_mapped);
    if (*status != 0)
        return;

    m_vram_unit = 0x100000;
    m_b_unit = 1024;
    m_c_base = 0;
    m_c_size = 0x300000;
    m_c_unit = 4096;
    m_vram_map = new (std::nothrow) rsx_bitmap(m_vram, (m_vram_size - m_vram_reserved) / m_vram_unit,
                                               m_vram_unit);
    m_io_map = new (std::nothrow) rsx_bitmap(m_io_mapped, m_io_size / m_io_unit, m_io_unit);
    m_b_map = new (std::nothrow) rsx_bitmap(m_b_base, b_count / m_b_unit, 1);
    m_c_map = new (std::nothrow) rsx_bitmap(m_c_base, m_c_size / m_c_unit, 1);
    m_tile_map = new (std::nothrow) rsx_bitmap(m_tile_base, tiles, 1);
    m_zcull_map = new (std::nothrow) rsx_bitmap(m_zcull_base, zculls, 1);
    RSX_ASSERT(m_vram_map != 0, 177);
    RSX_ASSERT(m_io_map != 0, 178);
    RSX_ASSERT(m_b_map != 0, 179);
    RSX_ASSERT(m_c_map != 0, 180);
    RSX_ASSERT(m_tile_map != 0, 181);
    RSX_ASSERT(m_zcull_map != 0, 182);

    u64 base = region_base(7);
    u32 size = region_size(7);
    u32 unit = context_dma::instance_size();
    m_dma_map = new (std::nothrow) rsx_bitmap(base, size / unit, unit);
    RSX_ASSERT(m_dma_map != 0, 188);
    base = region_base(8);
    size = region_size(8);
    unit = nv_class::instance_size();
    m_object_map = new (std::nothrow) rsx_bitmap(base, size / unit, unit);
    RSX_ASSERT(m_object_map != 0, 194);
    m_context_unit = rsx_context_unit_size();
    m_context_map = new (std::nothrow) rsx_bitmap(m_pages, m_pages_size / m_context_unit,
                                                  m_context_unit);
    RSX_ASSERT(m_context_map != 0, 199);
    memset_stub(m_regions, 0, sizeof(m_regions));
}

u64 rsx_memory::vram_offset(u64 address)
{
    u64 off = address - m_vram_base;
    RSX_ASSERT(off < m_vram_size, 580);
    return off;
}

u64 rsx_memory::offset(u64 address)
{
    u64 off = address - region_base(1);
    RSX_ASSERT(off < region_size(1), 561);
    return off;
}

rsx_mem_region *rsx_memory::allocate(u64 size, u64 b, u64 c, u64 tiles, u64 zculls)
{
    u32 slot;
    for (slot = 0; slot < 16; slot++)
        if (m_regions[slot] == 0)
            break;
    if (slot == 16)
        return 0;
    if ((size & (m_vram_unit - 1)) != 0)
        return 0;
    u64 a_at, b_at, c_at, t_at, z_at;
    bool a_ok = m_vram_map->allocate(size / m_vram_unit, &a_at);
    bool b_ok = m_b_map->allocate(b / m_b_unit, &b_at);
    bool c_ok = m_c_map->allocate(c / m_c_unit, &c_at);
    bool t_ok = m_tile_map->allocate(tiles, &t_at);
    bool z_ok = m_zcull_map->allocate(zculls, &z_at);
    if ((t_ok & z_ok & a_ok & b_ok & c_ok) == 0) {
        if (a_ok)
            m_vram_map->release(a_at, size / m_vram_unit);
        if (b_ok)
            m_b_map->release(b_at, b / m_b_unit);
        if (c_ok)
            m_c_map->release(c_at, c / m_c_unit);
        if (t_ok)
            m_tile_map->release(t_at, tiles);
        if (z_ok)
            m_zcull_map->release(z_at, zculls);
        return 0;
    }
    rsx_mem_region *r = (rsx_mem_region *)operator new(sizeof(rsx_mem_region), std::nothrow);
    m_regions[slot] = r;
    RSX_ASSERT(r != 0, 339);
    r->m_zculls = ((1 << zculls) - 1) << z_at;
    r->m_end = size + a_at;
    r->m_base = m_vram;
    r->m_tiles = ((1 << tiles) - 1) << t_at;
    r->m_lpar_address = a_at;
    r->m_memory = this;
    r->m_c_start = m_c_unit * c_at;
    r->m_c_end = c + r->m_c_start;
    r->m_handle = slot ^ 0x5A5A5A5A;
    m_regions[slot] = r;
    r->m_b_start = m_b_unit * b_at;
    r->m_b_end = b + r->m_b_start;
    return r;
}

rsx_memory *rsx_memory_create(u64 id)
{
    rsx_bus *b = rsx_get_device()->m_bus;
    RSX_ASSERT(b != 0, 84);
    RSX_ASSERT(g_rsx_memory == 0, 86);
    rsx_eieio();
    u32 n = rsx_reg(0x100320);
    u64 vram_base = b->vram_base();
    u32 vram_size = b->vram_size();
    u64 ioif = b->v13();
    u64 st;
    g_rsx_memory = new (std::nothrow) rsx_memory(id, vram_base, vram_size, ioif, 0, 15, 0, 8,
                                                 0, n + 1, &st);
    RSX_ASSERT(g_rsx_memory != 0, 98);
    return g_rsx_memory;
}

u64 rsx_memory::free(rsx_mem_region *r)
{
    RSX_ASSERT(r != 0, 347);
    rsx_get_device()->m_fifo->pause();
    for (u32 i = 0; i < popcount64(r->m_tiles); i++) {
        u32 t = lowest_bit(r->m_tiles) + i;
        u64 o = 16 * t;
        do {
            rsx_get_device()->m_graph->wait_idle();
            rsx_eieio();
            u32 v = rsx_reg(0x100600 + o) & ~3;
            rsx_eieio();
            rsx_reg(0x100600 + o) = v;
            rsx_eieio();
            rsx_reg(0x400D00 + o) = v;
            rsx_eieio();
            rsx_reg(0x406900 + o) = v;
            rsx_eieio();
            rsx_eieio();
        } while (rsx_reg(0x400D00 + o) != rsx_reg(0x100600 + o));
        u64 o4 = 4 * t;
        do {
            rsx_get_device()->m_graph->wait_idle();
            rsx_eieio();
            rsx_reg(0x100608 + o) = 0;
            rsx_eieio();
            rsx_reg(0x400D08 + o) = 0;
            rsx_eieio();
            rsx_reg(0x406908 + o) = 0;
            rsx_eieio();
            rsx_reg(0x100604 + o) = 0;
            rsx_eieio();
            rsx_reg(0x400D04 + o) = 0;
            rsx_eieio();
            rsx_reg(0x406904 + o) = 0;
            rsx_eieio();
            rsx_reg(0x100700 + o4) = 0;
            rsx_eieio();
            rsx_reg(0x400E00 + o4) = 0;
            rsx_eieio();
            rsx_reg(0x4068C0 + o4) = 0;
            rsx_eieio();
            rsx_reg(0x100600 + o) = 0;
            rsx_eieio();
            rsx_reg(0x400D00 + o) = 0;
            rsx_eieio();
            rsx_reg(0x406900 + o) = 0;
            rsx_eieio();
        } while (rsx_reg(0x400D08 + o) != rsx_reg(0x100608 + o)
                 || rsx_reg(0x400D00 + o) != rsx_reg(0x100600 + o)
                 || rsx_reg(0x400E00 + o4) != rsx_reg(0x100700 + o4));
    }
    for (u32 i = 0; i < popcount64(r->m_zculls); i++) {
        rsx_get_device()->m_graph->wait_idle();
        u64 o = 28 * (lowest_bit(r->m_zculls) + i);
        for (u64 k = 0; k < 28; k += 4) {
            rsx_eieio();
            rsx_reg(0x400620 + o + k) = 0;
        }
    }
    rsx_get_device()->m_fifo->resume();
    if (m_vram_map->release(r->m_lpar_address, ((u32)r->m_end - (u32)r->m_lpar_address) / m_vram_unit)
        || m_c_map->release((u32)r->m_c_start / m_c_unit, ((u32)r->m_c_end - (u32)r->m_c_start) / m_c_unit)
        || m_b_map->release(r->m_b_start / m_b_unit, (r->m_b_end - r->m_b_start) / m_b_unit))
        return RSX_ST_NO_ENTRY;
    if (m_tile_map->release(lowest_bit(r->m_tiles), popcount64(r->m_tiles)))
        return RSX_ST_NO_ENTRY;
    if (m_zcull_map->release(lowest_bit(r->m_zculls), popcount64(r->m_zculls)))
        return RSX_ST_NO_ENTRY;
    m_regions[r->m_handle ^ 0x5A5A5A5A] = 0;
    operator delete(r);
    return 0;
}
