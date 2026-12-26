#include "rsx_driver.h"

#define RSX_FILE "object/channel.cc"

u32 sub_211630(rsx_memory *m, u32 offset);

u32 rsx_channel::fetch_config()
{
    u32 bytes = rsx_get_device()->m_fifo->param(1);
    u32 req = rsx_get_device()->m_fifo->param(2);
    u32 max = rsx_get_device()->m_fifo->param(3);
    u32 a, b;
    if (bytes < 8)
        bytes = 8;
    else if (bytes > 256) {
        a = 248;
        goto req;
    }
    a = (((bytes >> 3) - 1) << 3) & 0xF8;
req:
    if (req < 32)
        req = 32;
    else if (req > 256) {
        b = 0xE000;
        goto max;
    }
    b = (((req >> 5) - 1) << 13) & 0xE000;
max:
    if (max > 15)
        max = 15;
    return b | a | ((max << 16) & 0x7F0000);
}

void rsx_channel::init_ramfc()
{
    u32 ramfc = rsx_get_device()->m_memory->offset(m_ramfc);
    u32 ramht = rsx_get_device()->m_memory->offset(m_ramht);
    for (int i = 0; i < 512; i++, ramht += 8) {
        ramin_wr32(ramht, 0);
        ramin_wr32(ramht + 4, 0);
    }
    for (u32 i = 0; i < 32; i++)
        ramin_wr32(ramfc + i * 4, 0);
    u32 config = fetch_config();
    u64 pushbuf = m_pushbuf->instance();
    u32 dma = rsx_get_device()->m_memory->offset(pushbuf);
    volatile u32 *p = (volatile u32 *)(g_rsx_ramin.base + ramfc);
    p[6] = config | 0x80000000;
    p[15] = (p[15] & 0xFFFE0000) | 0x1FFFF;
    p[11] = (p[11] & 0x80000000) | 0x7FFFFFFF;
    p[1] &= 3;
    p[0] &= 3;
    p[13] &= 3;
    u32 inst = sub_211630(rsx_get_device()->m_memory, dma);
    p = (volatile u32 *)(g_rsx_ramin.base + ramfc);
    p[3] = (p[3] & 0xFF000000) | (inst & 0xFFFFFF);
    rsx_get_device()->m_graph->init_channel_ctx(m_id);
}

void rsx_channel::init(u32 id, context_dma *pushbuf)
{
    m_id = id;
    m_pushbuf = pushbuf;
    RSX_ASSERT(rsx_get_device()->m_fifo != 0, 64);
    m_ramfc = rsx_get_device()->m_fifo->ramfc(m_id);
    m_ramht = rsx_get_device()->m_fifo->ramht(m_id);
    RSX_ASSERT(rsx_get_device()->m_graph != 0, 69);
    m_grctx = rsx_get_device()->m_graph->channel_ctx(m_id);
    init_ramfc();
    rsx_fifo *f = rsx_get_device()->m_fifo;
    u32 ch = m_id;
    f->set_instance(ch, rsx_get_device()->m_memory->offset(m_grctx));
    rsx_get_device()->m_fifo->enable_channel(m_id);
}

rsx_channel *rsx_channel::create(context_dma *pushbuf)
{
    u64 id;
    if (!rsx_get_device()->m_channel_ids->allocate(1, &id))
        return 0;
    rsx_channel *c = new (std::nothrow) rsx_channel;
    if (c == 0)
        return 0;
    c->init(id, pushbuf);
    return c;
}

void rsx_channel::fini()
{
    rsx_get_device()->m_fifo->disable_channel(m_id);
    rsx_get_device()->m_fifo->set_instance(m_id, 0xFFFFFF);
    u32 ramfc = rsx_get_device()->m_memory->offset(m_ramfc);
    u32 ramht = rsx_get_device()->m_memory->offset(m_ramht);
    for (int i = 0; i < 512; i++, ramht += 8) {
        ramin_wr32(ramht, 0);
        ramin_wr32(ramht + 4, 0);
    }
    for (int i = 0; i < 32; i++)
        ramin_wr32(ramfc + i * 4, 0);
}

void rsx_channel::bind(nv_class *o)
{
    RSX_ASSERT(o != 0, 116);
    hash_table *h = rsx_get_device()->m_hash;
    u32 ch = m_id;
    u32 handle = o->handle();
    h->add(ch, handle, rsx_get_device()->m_memory->offset(o->instance()), 1);
}

u64 rsx_channel::user_area()
{
    return rsx_get_device()->m_fifo->user_area(m_id);
}

void rsx_channel::unbind(sw_class *o)
{
    hash_table *h = rsx_get_device()->m_hash;
    u32 ch = m_id;
    h->remove(ch, o->class_id());
}

void rsx_channel::unbind(context_dma *o)
{
    RSX_ASSERT(o != 0, 170);
    hash_table *h = rsx_get_device()->m_hash;
    u32 ch = m_id;
    h->remove(ch, o->handle());
}

void rsx_channel::unbind(nv_class *o)
{
    RSX_ASSERT(o != 0, 129);
    hash_table *h = rsx_get_device()->m_hash;
    u32 ch = m_id;
    h->remove(ch, o->handle());
}

void rsx_channel::bind(sw_class *o)
{
    RSX_ASSERT(o != 0, 139);
    hash_table *h = rsx_get_device()->m_hash;
    u32 ch = m_id;
    u32 cls = o->class_id();
    h->add(ch, cls, rsx_get_device()->m_memory->offset(o->instance()), 2);
}

void rsx_channel::destroy()
{
    u32 id = m_id;
    rsx_get_device()->m_channel_ids->release(id, 1);
    fini();
    delete this;
}

void rsx_channel::bind(context_dma *o)
{
    RSX_ASSERT(o != 0, 161);
    hash_table *h = rsx_get_device()->m_hash;
    u32 ch = m_id;
    u32 handle = o->handle();
    h->add(ch, handle, rsx_get_device()->m_memory->offset(o->instance()), 1);
}
