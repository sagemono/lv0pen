#include "rsx_driver.h"

#define RSX_FILE "object/context_dma.cc"

static inline void ramin_word(u32 off, int i, u32 v)
{
    ((u32 *)((u64)off + (u64)g_rsx_ramin.base))[i] = v;
}

u32 sub_212088(rsx_memory *m, u64 address);

u32 context_dma::instance_size()
{
    return 16;
}

u32 context_dma::handle()
{
    return m_handle;
}

u64 context_dma::instance()
{
    return m_instance;
}

u32 context_dma::offset()
{
    return (u32)m_offset;
}

void context_dma::clear_instance()
{
    u64 inst = m_instance;
    u32 off = rsx_get_device()->m_memory->offset(inst);
    ramin_word(off, 0, 0xFFFFFFFF);
    ramin_word(off, 1, 0);
    ramin_word(off, 2, 0xFFFFFFFF);
    ramin_word(off + 4, 2, 0xFFFFFFFF);
}

context_dma *context_dma::create(u32 handle)
{
    u64 inst = 0;
    RSX_ASSERT(rsx_get_device()->m_memory->m_dma_map->allocate(1, &inst), 56);
    context_dma *d = new (std::nothrow) context_dma(handle, inst);
    RSX_ASSERT(d != 0, 60);
    return d;
}

void context_dma::destroy(context_dma *d)
{
    RSX_ASSERT(d != 0, 68);
    rsx_get_device()->m_fifo->pause();
    u64 inst = d->m_instance;
    d->clear_instance();
    delete d;
    rsx_get_device()->m_memory->m_dma_map->release(inst, 1);
    rsx_get_device()->m_fifo->resume();
}

void context_dma::set(int target, int kind, u64 address, u32 size)
{
    u32 flags;
    switch (target) {
    case 1:
        flags = 0x3002;
        break;
    case 2:
        flags = 0x3003;
        break;
    case 3:
        flags = 0x303D;
        break;
    default:
        RSX_ASSERT(0, 139);
    }
    u32 offset;
    switch (kind) {
    case 4:
        offset = sub_212088(rsx_get_device()->m_memory, address);
        flags |= offset << 20;
        break;
    case 8:
        offset = address;
        flags |= 0x20000 | (offset << 20);
        break;
    default:
        RSX_ASSERT(0, 162);
    }
    RSX_ASSERT((offset & 0xF) == 0, 166);
    m_offset = offset;
    u32 limit = 0;
    if (size != 0)
        limit = size - 1;
    u64 inst = m_instance;
    u32 off = rsx_get_device()->m_memory->offset(inst);
    ramin_word(off, 0, flags);
    ramin_word(off, 1, limit);
    ramin_word(off, 2, offset | 3);
    ramin_word(off + 4, 2, offset | 3);
}
