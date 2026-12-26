#include "gbe_work.h"
#include "heap.h"
#include "driver_api.h"

gbe_work *g_gbe_work;

gbe_work::gbe_work()
{
}

gbe_work *get_gbe_work()
{
    return g_gbe_work;
}

u64 gbe_work::allocate(u64 size, u64 align)
{
    u64 aligned = (m_cursor + align - 1) & -align;
    m_cursor = aligned + size;
    return aligned;
}

void gbe_work::init(u64 order)
{
    u64 shift = 16;
    m_io = 0;
    if (order > 19)
        shift = 20;
    u64 size = 1UL << order;
    allocate_io_segment_at(0, 0, 0, size, shift, &m_io);
    m_region = (char *)allocate_pages(t_page_pool, order);
    u64 io = m_io;
    char *real = m_region;
    if (size != 0) {
        u64 page = 1UL << shift;
        for (u64 end = page; end - page < size; end += page) {
            put_iopte_real(0, io, (u64)real, 0, 0xF800000000000000UL);
            io += page;
            real += page;
        }
    }
    m_size = size;
    m_cursor = (u64)m_region;
    g_gbe_work = this;
}
