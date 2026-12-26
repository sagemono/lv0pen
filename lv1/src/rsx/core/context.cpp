#include "rsx_driver.h"
#include "lpar.h"
#include "driver_api.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define RSX_FILE "core/context.cc"

class io_bus {
public:
    u64 reserve_segment_at(u64 address);
};
extern io_bus **g_io_buses;

u64 rsx_eic_attach(u64 irq, u64 *outlet);
u64 rsx_eic_detach(u64 irq);
void rsx_eic_raise(rsx_eic *e, u64 a, u64 irq);

rsx_context *g_rsx_contexts[16];
u32 g_rsx_flip_bits[8];
rsx_context *g_rsx_flip_owners[8];
int g_rsx_context_count;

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

#define RSX_QUIESCED(body)                                      \
    do {                                                        \
        rsx_get_device()->m_fifo->pause();                      \
        rsx_get_device()->m_graph->wait_idle();                 \
        body;                                                   \
        rsx_get_device()->m_fifo->resume();                     \
    } while (0)

rsx_context *rsx_context_find(u32 id)
{
    for (int i = 0; i < 16; i++) {
        rsx_context *c = g_rsx_contexts[i];
        if (c && c->m_channel && c->m_id == id)
            return c;
    }
    return 0;
}

u32 rsx_context::id()
{
    return m_id;
}

u64 rsx_context::driver_info()
{
    return m_info_lpar;
}

u32 rsx_context_unit_size()
{
    return 0x4000;
}

context_dma *rsx_context::buffer_dma(u32 head, u32 buffer)
{
    if (head > 7)
        return 0;
    rsx_display_buffer *b;
    if (buffer == 15) {
        u32 n = g_rsx_flip_bits[head];
        if (n > 7)
            return 0;
        b = &g_rsx_flip_owners[head]->m_buffers[n];
    } else {
        if (buffer > 7)
            return 0;
        b = &m_buffers[buffer];
    }
    context_dma *d = b->dma;
    if (d == 0 || !b->valid)
        return 0;
    return d;
}

u32 rsx_context::take_interrupts()
{
    volatile u32 *p = (volatile u32 *)(m_info + 4796);
    u32 v = *p;
    *p = 0;
    return v;
}

u64 rsx_context::release_display_buffer(u32 i)
{
    if (i > 7)
        return RSX_ST_ILLEGAL;
    rsx_display_buffer *b = &m_buffers[i];
    if (b->valid) {
        if (b->dma) {
            context_dma::destroy(b->dma);
            b->dma = 0;
        }
        b->valid = false;
    }
    return 0;
}

void rsx_context::release_dmas()
{
    context_dma::destroy(m_dmas[1]);
    m_dmas[1] = 0;
    context_dma::destroy(m_dmas[0]);
    m_dmas[0] = 0;
    if (m_flags & 4) {
        context_dma::destroy(m_dmas[3]);
        m_dmas[3] = 0;
        context_dma::destroy(m_dmas[4]);
        m_dmas[4] = 0;
    }
    if (m_flags & 8) {
        context_dma::destroy(m_ctx_dmas[4]);
        m_ctx_dmas[4] = 0;
        context_dma::destroy(m_ctx_dmas[5]);
        m_ctx_dmas[5] = 0;
    }
    if (m_flags & 0x40) {
        context_dma::destroy(m_ctx_dmas[4]);
        m_ctx_dmas[4] = 0;
    }
    if (m_flags & 0x20) {
        context_dma::destroy(m_ctx_dmas[3]);
        m_ctx_dmas[3] = 0;
    }
}

rsx_context *rsx_context_find_by_channel(u32 channel)
{
    for (u32 i = 0; i < 16; i++) {
        rsx_context *c = g_rsx_contexts[i];
        if (c && c->m_channel && c->m_channel->id() == channel)
            return g_rsx_contexts[i];
    }
    return 0;
}

static inline u64 rsx_region_lpar(rsx_mem_region *r)
{
    return r->m_lpar_address - r->m_memory->m_vram + r->m_memory->m_vram_base;
}

void rsx_context::create_dmas()
{
    m_dmas[0] = context_dma::create(0xFEED0000);
    RSX_ASSERT(m_dmas[0] != 0, 655);
    m_dmas[0]->set(3, 4, rsx_region_lpar(m_region), m_region->m_end - m_region->m_lpar_address);
    m_dmas[1] = context_dma::create(0xFEED0001);
    RSX_ASSERT(m_dmas[1] != 0, 664);
    m_dmas[1]->set(3, 8, m_io, m_io_size);
    if (m_flags & 4) {
        m_dmas[3] = context_dma::create(0xFEED0003);
        RSX_ASSERT(m_dmas[3] != 0, 676);
        m_dmas[3]->set(1, 4, rsx_region_lpar(m_region) + 0x4000000, 4096);
        m_dmas[4] = context_dma::create(0xFEED0004);
        RSX_ASSERT(m_dmas[4] != 0, 684);
        m_dmas[4]->set(3, 4, rsx_region_lpar(m_region) + 0x4000000, 4096);
    }
    if (m_flags & 8) {
        u64 a = (m_io + 0xF000000) | 0x3F000;
        m_ctx_dmas[4] = context_dma::create(0x13378086);
        m_ctx_dmas[4]->set(3, 8, a, 4096);
        m_ctx_dmas[5] = context_dma::create(0x13378080);
        m_ctx_dmas[5]->set(1, 8, a, 4096);
    }
    if (m_flags & 0x40) {
        u64 a = m_io + 0xF000000;
        m_ctx_dmas[4] = context_dma::create(0x13378086);
        m_ctx_dmas[4]->set(3, 8, a, 4096);
    }
    if (m_flags & 0x20) {
        u64 a = m_io + 0xE000000;
        m_ctx_dmas[3] = context_dma::create(0xBAD68000);
        m_ctx_dmas[3]->set(2, 8, a, 0x1000000);
    }
    context_dma **d = &m_report_dmas[15];
    u64 a = m_io + 0xF100000;
    for (u32 h = 0x6660420F; h != 0x66604207; h--, d--, a += 64) {
        *d = context_dma::create(h);
        (*d)->set(2, 8, a, 64);
    }
}

context_dma *rsx_context::report_dma(u32 i)
{
    RSX_ASSERT(i <= 15, 595);
    return m_report_dmas[i];
}

rsx_context *rsx_context_get(u32 slot)
{
    RSX_ASSERT(slot <= 15, 140);
    return g_rsx_contexts[slot];
}

u64 rsx_set_semaphores(u32 i, u32 value, u32 add)
{
    if (i > 15)
        return RSX_ST_ILLEGAL;
    for (u32 n = 0; n < 16; n++) {
        rsx_context *c = rsx_context_get(n);
        if (c == 0)
            continue;
        u32 *s = (u32 *)(c->m_semaphores + 16 * i);
        u32 last = 0;
        if (add == 0) {
            s[0] = value;
            s[1] = value;
            s[2] = value;
        } else {
            s[0] += value;
            s[1] += value;
            s[2] = value + s[1];
            last = s[2];
        }
        s[3] = last + value;
    }
    return 0;
}

bool rsx_mem_region_in_use(rsx_mem_region *r)
{
    for (u32 n = 0; n < 16; n++) {
        rsx_context *c = rsx_context_get(n);
        if (c && c->m_region == r)
            return true;
    }
    return false;
}

void rsx_context::release_io()
{
    context_dma::destroy(m_ctx_dmas[2]);
    context_dma::destroy(m_ctx_dmas[1]);
    context_dma::destroy(m_ctx_dmas[0]);
    context_dma::destroy(m_ctx_dmas[7]);
    context_dma::destroy(m_ctx_dmas[6]);
    for (u32 i = 0; i < 16; i++)
        context_dma::destroy(m_report_dmas[i]);
    m_region->m_memory->m_io_map->release(m_instance_index, 1);
    m_instance_handle = 0xFFFFFFFFUL;
    m_semaphores_at = 0xFFFFFFFFUL;
    m_notifies_at = 0xFFFFFFFFUL;
    m_reports_at = 0xFFFFFFFFUL;
    m_instance = ~0UL;
}

void rsx_context::attach_irq()
{
    RSX_ASSERT(rsx_eic_attach(m_slot + 7, &m_irq) == 0, 972);
    u32 *info = (u32 *)m_info;
    bool no_irq = m_no_irq;
    info[1198] = m_irq;
    info[1199] = 0;
    if (no_irq)
        info[1200] = 0;
    else
        info[1200] = ~0U;
}

void rsx_context::create_channel()
{
    m_push_dma = (m_flags & 0x10) ? m_dmas[0] : m_dmas[1];
    RSX_ASSERT(m_push_dma != 0, 855);
    m_channel = rsx_channel::create(m_push_dma);
    RSX_ASSERT(m_channel != 0, 858);
    m_channel->bind(m_dmas[0]);
    m_channel->bind(m_dmas[1]);
    if (m_flags & 4) {
        m_channel->bind(m_dmas[3]);
        m_channel->bind(m_dmas[4]);
    }
    if (m_flags & 8) {
        m_channel->bind(m_ctx_dmas[5]);
        m_channel->bind(m_ctx_dmas[4]);
    }
    if (m_flags & 0x40)
        m_channel->bind(m_ctx_dmas[4]);
    if (m_flags & 0x20)
        m_channel->bind(m_ctx_dmas[3]);
    m_channel->bind(m_ctx_dmas[0]);
    m_channel->bind(m_ctx_dmas[1]);
    m_channel->bind(m_ctx_dmas[7]);
    m_channel->bind(m_ctx_dmas[6]);
    m_channel->bind(m_ctx_dmas[2]);
    m_channel->bind(m_objects[0]);
    m_channel->bind(m_objects[1]);
    m_channel->bind(m_objects[2]);
    m_channel->bind(m_objects[3]);
    m_channel->bind(m_objects[4]);
    m_channel->bind(m_objects[5]);
    m_channel->bind(m_objects[6]);
    m_channel->bind(m_objects[7]);
    m_channel->bind(m_sw);
    for (u32 i = 0; i < 16; i++)
        m_channel->bind(report_dma(i));
}

struct flip_report {
    u64 m_0;
    u64 m_8;
    u32 flags;
    char pad[44];
};

u64 rsx_context::set_flip_owner(u32 head, int bit)
{
    if (head > 7)
        return RSX_ST_ILLEGAL;
    volatile flip_report *h = (volatile flip_report *)(m_info + ((u64)head << 6) + 4272);
    h->flags = h->flags | 0x40000000 | (1 << bit);
    g_rsx_flip_bits[head] = bit;
    g_rsx_flip_owners[head] = this;
    return 0;
}

u64 rsx_context::iomap(u64 io_offset, u64 lpar_address, u64 size, u64 flags)
{
    u64 page = m_io_page;
    if (size % page != 0 || io_offset % page != 0 || lpar_address % page != 0
        || size + io_offset > m_io_size)
        return RSX_ST_ILLEGAL;
    u64 attr;
    if (flags != 0)
        attr = flags;
    else
        attr = 0xE000000000000000UL;
    for (u32 off = 0; off < size; off += m_io_page)
        if (put_iopte(0, io_offset + m_io + off, lpar_address + off, 1, attr, 1) != 0)
            return RSX_ST_ILLEGAL;
    return 0;
}

void rsx_contexts_init()
{
    memset_stub(g_rsx_contexts, 0, sizeof(g_rsx_contexts));
    memset(g_rsx_flip_bits, 0xFF, sizeof(g_rsx_flip_bits));
    g_rsx_context_count = 0;
    for (u64 a = 0x80000000UL; a != 0xE0000000UL; a += 0x20000000) {
        (*g_io_buses)->reserve_segment_at(a);
        (*g_io_buses)->reserve_segment_at(a + 0x10000000);
    }
}

u64 rsx_context::control()
{
    RSX_ASSERT(m_channel != 0, 455);
    return m_channel->user_area();
}

void rsx_flip_owner(u32 head, u32 *id, u32 *bit)
{
    if (id)
        *id = ~0U;
    if (bit)
        *bit = ~0U;
    if (head <= 7) {
        if (id) {
            rsx_context *c = g_rsx_flip_owners[head];
            if (c)
                *id = c->m_id;
        }
        if (bit)
            *bit = g_rsx_flip_bits[head];
    }
}

void rsx_contexts_raise_pending()
{
    for (rsx_context **p = g_rsx_contexts; p != g_rsx_contexts + 16; p++) {
        rsx_context *c = *p;
        if (c && (*(u32 *)(c->m_info + 4796) & *(u32 *)(c->m_info + 4800)) != 0)
            rsx_eic_raise(rsx_driver_device()->m_eic, c->m_slot, 7);
    }
}

u64 rsx_context::set_display_buffer(u32 i, u32 width, u32 height, u32 pitch, u32 offset)
{
    if (i > 7 || width > 0x1000 || height > 0x1000)
        return RSX_ST_ILLEGAL;
    u32 size = m_region->m_end - m_region->m_lpar_address;
    if (offset >= size || offset + height * 4 * width >= size)
        return RSX_ST_ILLEGAL;
    rsx_display_buffer *b = &m_buffers[i];
    extern u32 g_rsx_buffer_handles[];
    u32 base = g_rsx_buffer_handles[i];
    u32 ch = m_channel->id();
    if (b->valid) {
        if (b->dma) {
            context_dma::destroy(b->dma);
            b->dma = 0;
        }
        b->valid = false;
    }
    b->width = width;
    b->height = height;
    b->pitch = pitch;
    b->offset = offset;
    b->valid = true;
    b->address = rsx_region_lpar(m_region) + offset;
    b->dma = context_dma::create(ch | base | (16 * i));
    b->dma->set(3, 4, b->address, b->height * b->pitch);
    for (u32 n = 0; n < 16; n++) {
        rsx_context *c = rsx_context_get(n);
        if (c && c->m_channel)
            c->m_channel->bind(b->dma);
    }
    return 0;
}

template <class T> static inline void release_object(T *o)
{
    if (o) {
        o->release();
        operator delete(o);
    }
}

void rsx_context::release_objects()
{
    release_object(m_sw);
    m_sw = 0;
    release_object(m_objects[7]);
    m_objects[7] = 0;
    release_object(m_objects[6]);
    m_objects[6] = 0;
    release_object(m_objects[5]);
    m_objects[5] = 0;
    release_object(m_objects[4]);
    m_objects[4] = 0;
    release_object(m_objects[3]);
    m_objects[3] = 0;
    release_object(m_objects[2]);
    m_objects[2] = 0;
    release_object(m_objects[1]);
    m_objects[1] = 0;
    release_object(m_objects[0]);
    m_objects[0] = 0;
}

static inline nv_class *rsx_new_object(u16 cls, u32 handle)
{
    nv_class *o = (nv_class *)operator new(sizeof(nv_class), std::nothrow);
    if (o)
        o->init(cls, handle);
    return o;
}

void rsx_context::create_objects()
{
    m_objects[0] = rsx_new_object(0x30, 0);
    RSX_ASSERT(m_objects[0] != 0, 782);
    m_objects[1] = rsx_new_object((t_partition->m_restricted ? 0 : 0x4067) + 0x30, 0x31337000);
    RSX_ASSERT(m_objects[1] != 0, 792);
    m_objects[2] = rsx_new_object(0x39, 0x31337303);
    m_objects[3] = rsx_new_object(0x39, 0x3137C0DE);
    RSX_ASSERT(m_objects[2] != 0, 797);
    RSX_ASSERT(m_objects[3] != 0, 798);
    m_objects[4] = rsx_new_object(0x309E, 0x31337A73);
    m_objects[5] = rsx_new_object(0x3062, 0x313371C3);
    RSX_ASSERT(m_objects[4] != 0, 803);
    RSX_ASSERT(m_objects[5] != 0, 804);
    m_objects[6] = rsx_new_object(0x3089, 0x3137AF00);
    m_objects[7] = rsx_new_object(0x308A, 0x31337808);
    RSX_ASSERT(m_objects[6] != 0, 809);
    RSX_ASSERT(m_objects[7] != 0, 810);
    sw_class *sw = (sw_class *)operator new(sizeof(sw_class), std::nothrow);
    if (sw)
        sw->init(0xCAFEBABE, sw_driver_method);
    m_sw = sw;
    RSX_ASSERT(m_sw != 0, 814);
}

struct rsx_notify {
    u64 m_timestamp;
    u32 m_info;
    u16 m_value;
    u16 m_status;
};

struct rsx_report {
    u64 m_timestamp;
    u32 m_value;
    u32 m_status;
};

u64 rsx_context::allocate_io()
{
    if (!m_region->m_memory->m_io_map->allocate(1, &m_instance_index))
        return 0xFFFFFFFEUL;
    rsx_memory *mem = m_region->m_memory;
    m_instance = mem->m_io_base + (m_instance_index - mem->m_io_mapped);
    m_instance_handle = (u32)mem->m_io_map->m_unit;
    m_notifies_at = m_instance + 4096;
    m_semaphores_at = m_instance;
    m_reports_at = m_instance + 5120;
    m_fb_at = rsx_get_device()->m_memory->region_base(12);
    m_notifies = m_notifies_at;
    for (u64 i = 0; i < 8; i++) {
        for (u32 k = 0; k < 4; k++) {
            rsx_notify *n = &(*(rsx_notify **)&m_notifies)[4 * (u32)i + k];
            n->m_timestamp = ~0UL;
            n->m_info = 0;
            n->m_value = 0;
            n->m_status = 0;
        }
        m_report_dmas[i] = context_dma::create(i + 0x66604200);
        m_report_dmas[i]->set(2, 4, m_notifies + (i << 6), 64);
    }
    RSX_ASSERT((m_semaphores_at & 0xFFF) == 0, 501);
    m_semaphores = m_semaphores_at;
    for (u32 i = 0; i < 256; i++) {
        u32 *s = (u32 *)(m_semaphores + 16 * i);
        s[0] = 0x1337C0D3;
        s[1] = 0x1337BABE;
        s[2] = 0x1337BEEF;
        s[3] = 0x1337F001;
    }
    m_ctx_dmas[0] = context_dma::create(0x66606660);
    m_ctx_dmas[0]->set(3, 4, m_semaphores_at, 4096);
    m_ctx_dmas[1] = context_dma::create(0x66616661);
    m_ctx_dmas[1]->set(1, 4, m_semaphores_at, 4096);
    m_ctx_dmas[6] = context_dma::create(0x56616660);
    m_ctx_dmas[6]->set(3, 4, m_fb_at, 4096);
    m_ctx_dmas[7] = context_dma::create(0x56616661);
    m_ctx_dmas[7]->set(1, 4, m_fb_at, 4096);
    m_reports = m_reports_at;
    for (u32 i = 0; i < 2048; i++) {
        rsx_report *r = &(*(rsx_report **)&m_reports)[i];
        r->m_timestamp = ~0UL;
        r->m_value = 0;
        r->m_status = ~0U;
    }
    m_ctx_dmas[2] = context_dma::create(0x66626660);
    m_ctx_dmas[2]->set(3, 4, m_reports_at, 0x8000);
    return 0;
}

bool rsx_context::init_driver_info()
{
    if (!rsx_get_device()->m_memory->m_context_map->allocate(1, &m_info_index))
        return false;
    u64 index = m_info_index;
    u64 pages = rsx_get_device()->m_memory->m_pages;
    rsx_memory *mem = rsx_get_device()->m_memory;
    m_info = (char *)m_info_index;
    m_info_lpar = index - pages + mem->m_pages_mapped;
    u32 *info = (u32 *)m_info;
    for (u32 i = 0; i < 2792; i++)
        info[i] = 0;
    info[0] = 529;
    info[1] = rsx_get_device()->m_bus->chip();
    info[2] = m_region->m_end - m_region->m_lpar_address;
    info[3] = m_channel->id();
    info[5] = rsx_get_device()->m_mem_clock->frequency();
    info[4] = rsx_get_device()->m_core_clock->frequency();
    rsx_mem_region *r = m_region;
    info[6] = popcount64(r->m_tiles);
    info[7] = popcount64(r->m_zculls);
    info[8] = r->m_b_end - r->m_b_start;
    info[9] = r->m_c_end - r->m_c_start;
    rsx_eieio();
    ((u8 *)info)[40] = popcount64((rsx_reg(0x1540) >> 8) & 0x1FF);
    rsx_eieio();
    ((u8 *)m_info)[41] = 4 * popcount64(rsx_reg(0x1540) & 0xFF);
    rsx_eieio();
    ((u8 *)m_info)[42] = (rsx_reg(0x100200) & 3) + 1;
    info = (u32 *)m_info;
    info[11] = m_notifies_at - m_instance;
    info[21] = m_flags;
    info[12] = m_semaphores_at - m_instance;
    info[13] = m_reports_at - m_instance;
    for (u32 i = 0; i < 16; i++)
        ((u32 *)m_info)[534 + i] = m_report_dmas[i]->handle();
    ((u32 *)m_info)[22] = m_dmas[0]->handle();
    ((u32 *)m_info)[23] = m_dmas[1]->handle();
    ((u32 *)m_info)[24] = 0;
    ((u32 *)m_info)[25] = m_ctx_dmas[0]->handle();
    ((u32 *)m_info)[26] = m_ctx_dmas[1]->handle();
    ((u32 *)m_info)[28] = m_ctx_dmas[6]->handle();
    ((u32 *)m_info)[29] = m_ctx_dmas[7]->handle();
    ((u32 *)m_info)[27] = m_ctx_dmas[2]->handle();
    ((u32 *)m_info)[30] = m_ctx_dmas[3] ? m_ctx_dmas[3]->handle() : 0;
    for (u32 i = 0; i < 8; i++)
        ((u32 *)m_info)[278 + i] = m_objects[i]->handle();
    ((u32 *)m_info)[286] = m_sw->class_id();
    ((u32 *)m_info)[1198] = m_irq;
    info = (u32 *)m_info;
    u64 vram = rsx_region_lpar(m_region) - rsx_get_device()->m_bus->vram_base();
    info[2775] = vram;
    info[2776] = m_io;
    rsx_eieio();
    *(u16 *)((char *)info + 11108) = (rsx_reg(0x1540) >> 8) & 0x1FF;
    rsx_eieio();
    *((u8 *)info + 11110) = rsx_reg(0x1540);
    return true;
}

bool rsx_context::map_io()
{
    m_io_size = 0x10000000;
    u64 n;
    rsx_get_device()->m_channel_ids->allocate(1, &n);
    rsx_get_device()->m_channel_ids->release(n, 1);
    u32 shift = 63 - __builtin_clzl(m_io_page);
    u64 lpar = t_partition->m_entry.m_id;
    u64 slot = n;
    if (m_flags & 0x400) {
        u64 a = (slot << 29) + 0x80000000UL;
        m_io_size = 0x20000000;
        if (allocate_partition_io_segment_at(lpar, a, 0x20000000, 0, 0x10000000, shift, 1, &m_io) != 0)
            RSX_ASSERT(0, 1047);
        if (allocate_partition_io_segment_at(lpar, a + 0x10000000, m_io_size, 0, 0x10000000, shift, 1,
                                             &m_io2) != 0)
            RSX_ASSERT(0, 1056);
        RSX_ASSERT(m_io != 0 || m_io2 == a + 0x10000000, 1067);
        return true;
    }
    if (allocate_partition_io_segment_at(t_partition->m_entry.m_id, (slot << 28) + 0x80000000UL, m_io_size, 0,
                                         m_io_size, shift, 1, &m_io) == 0) {
        m_io2 = 0;
        return true;
    }
    return false;
}

rsx_context::rsx_context(u64 *status, u64 lpar, rsx_mem_region *r, u64 flags, u32 slot)
{
    m_id = slot ^ 0x55555555;
    m_lpar = lpar;
    m_region = r;
    m_slot = slot;
    m_no_irq = false;
    m_io_page = 0x100000;
    m_flags = flags;
    m_dmas[3] = 0;
    m_dmas[4] = 0;
    m_ctx_dmas[3] = 0;
    m_ctx_dmas[4] = 0;
    m_ctx_dmas[5] = 0;
    if (flags & 2)
        m_io_page = 0x10000;
    if (m_flags & 8)
        m_flags &= ~0x40UL;
    if (m_flags & 0x80) {
        RSX_QUIESCED(rsx_get_device()->m_graph->hold(false));
    }
    if (m_flags & 0x200) {
        RSX_QUIESCED(rsx_get_device()->m_graph->hold(true));
    }
    if (m_flags & 0x100) {
        RSX_QUIESCED(rsx_wr32(0x405018, rsx_rd32(0x405018) | 0x40000000));
    }
    if (m_flags & 0x800)
        m_no_irq = true;
    allocate_io();
    create_objects();
    map_io();
    create_dmas();
    create_channel();
    init_driver_info();
    attach_irq();
    for (u32 i = 0; i < 8; i++) {
        m_buffers[i].dma = 0;
        m_buffers[i].valid = false;
    }
    g_rsx_context_count++;
}

rsx_context *rsx_context_create(u64 lpar, rsx_mem_region *r, u64 flags)
{
    u32 slot = 0;
    for (;;) {
        if (g_rsx_contexts[slot] == 0)
            break;
        if (++slot == 16)
            return 0;
    }
    u64 st;
    rsx_context *c = new (std::nothrow) rsx_context(&st, lpar, r, flags, slot);
    g_rsx_contexts[slot] = c;
    RSX_ASSERT(c != 0, 125);
    return c;
}

template <int LO, int W> static inline void ramfc_clear(volatile u32 *p)
{
    union {
        u32 raw;
        rsx_bits<LO, W> b;
    } u;
    u.raw = *p;
    u.b.f = 0;
    *p = u.raw;
}

void rsx_context::setup_fifo(u32 put, u32 get, u32 ref)
{
    rsx_get_device()->m_fifo->pause();
    rsx_get_device()->m_graph->wait_idle();
    if ((rsx_rd32(0x3204) & 0x1FF) != m_channel->id()) {
        u64 ramfc = m_channel->m_ramfc;
        volatile u32 *fc = (volatile u32 *)((u64)(u32)rsx_get_device()->m_memory->offset(ramfc)
                                            + (u64)g_rsx_ramin.base);
        fc[1] = (fc[1] & 3) | (put & ~3);
        fc[0] = (fc[0] & 3) | (get & ~3);
        fc[2] = (fc[2] & 0) | ref;
        ramfc_clear<17, 1>(&fc[5]);
        fc[18] &= 0;
        ramfc_clear<18, 11>(&fc[5]);
        ramfc_clear<2, 11>(&fc[4]);
        ramfc_clear<4, 1>(&fc[8]);
        ramfc_clear<16, 1>(&fc[5]);
        ramfc_clear<2, 11>(&fc[5]);
        ramfc_clear<0, 1>(&fc[5]);
        rsx_timing();
    }
    if ((rsx_rd32(0x3204) & 0x1FF) == m_channel->id()) {
        rsx_wr32(0x3244, get);
        rsx_wr32(0x3240, put);
        rsx_wr32(0x3270, 0);
        rsx_wr32(0x3210, 0);
        rsx_wr32(0x3248, ref);
        rsx_set<17, 1>(0x3228, 0);
        rsx_wr32(0x32A0, 0);
        rsx_wr32(0x32A4, 0);
        rsx_wr32(0x32A8, 0);
        rsx_wr32(0x32AC, 0);
        rsx_wr32(0x3228, 0);
        rsx_wr32(0x3238, 0);
        rsx_wr32(0x3230, 0);
        rsx_wr32(0x3214, 16);
        rsx_wr32(0x3308, 0);
        rsx_wr32(0x3258, 0);
        rsx_wr32(0x400F5C, 2);
        rsx_set<4, 1>(0x3254, 0);
        for (u32 i = 0; i < 512; i++) {
            rsx_wr32(0x90000 + 8 * i, 0);
            rsx_wr32(0x90004 + 8 * i, i | 0xFFFFFF00);
        }
    }
    *(volatile u32 *)((u64)(u32)((m_channel->id() << 12) + 0xC00040) + (u64)g_rsx_regs.base) = put;
    *(volatile u32 *)((u64)(u32)((m_channel->id() << 12) + 0xC00044) + (u64)g_rsx_regs.base) = get;
    *(volatile u32 *)((u64)(u32)((m_channel->id() << 12) + 0xC00048) + (u64)g_rsx_regs.base) = ref;
    u32 mode = rsx_rd32(0x2510);
    rsx_wr32(0x2510, mode & ~(1 << m_channel->id()));
    mode = rsx_rd32(0x2510);
    rsx_wr32(0x2510, mode & ~(1 << m_channel->id()));
    rsx_get_device()->m_fifo->resume();
}

void rsx_context::destroy_channel()
{
    setup_fifo(0, 0, 0);
    for (u32 i = 0; i < 16; i++)
        m_channel->unbind(report_dma(i));
    m_channel->unbind(m_sw);
    m_channel->unbind(m_objects[0]);
    m_channel->unbind(m_objects[1]);
    m_channel->unbind(m_objects[2]);
    m_channel->unbind(m_objects[3]);
    m_channel->unbind(m_objects[4]);
    m_channel->unbind(m_objects[5]);
    m_channel->unbind(m_objects[6]);
    m_channel->unbind(m_objects[7]);
    m_channel->unbind(m_ctx_dmas[0]);
    m_channel->unbind(m_ctx_dmas[1]);
    m_channel->unbind(m_ctx_dmas[2]);
    m_channel->unbind(m_dmas[0]);
    m_channel->unbind(m_dmas[1]);
    if (m_flags & 4) {
        m_channel->unbind(m_dmas[3]);
        m_channel->unbind(m_dmas[4]);
    }
    if (m_flags & 8) {
        m_channel->unbind(m_ctx_dmas[5]);
        m_channel->unbind(m_ctx_dmas[4]);
    }
    if (m_flags & 0x40)
        m_channel->unbind(m_ctx_dmas[4]);
    if (m_flags & 0x20)
        m_channel->unbind(m_ctx_dmas[3]);
    m_channel->destroy();
    m_channel = 0;
}

rsx_context::~rsx_context()
{
    destroy_channel();
    if (!(m_flags & 0x400)) {
        if (release_io_segment(0, m_io, 1, 1) == 0)
            goto cleared;
    } else if (release_io_segment(0, m_io, 1, 1) == 0 && release_io_segment(0, m_io2, 1, 1) == 0) {
cleared:
        m_io_size = 0;
        m_io_page = 0;
        m_io = 0;
        m_io2 = 0;
    }
    memset(m_info, 0xFF, 11168);
    rsx_driver_device()->m_memory->m_context_map->release(m_info_index, 1);
    m_info_lpar = 0;
    m_info = (char *)~0UL;
    release_dmas();
    release_objects();
    rsx_eic_detach(m_slot + 7);
    m_irq = ~0UL;
    for (u32 i = 0; i < 8; i++) {
        rsx_display_buffer *b = &m_buffers[i];
        if (b->valid) {
            if (b->dma) {
                context_dma::destroy(b->dma);
                b->dma = 0;
            }
            b->valid = false;
        }
    }
    release_io();
    for (int h = 0; h < 8; h++) {
        if (g_rsx_flip_owners[h] == this) {
            g_rsx_flip_owners[h] = 0;
            g_rsx_flip_bits[h] = 255;
        }
    }
    rsx_get_device()->m_video->release_channel(m_id);
    m_region = 0;
    if (m_flags & 0x100) {
        RSX_QUIESCED(rsx_wr32(0x405018, rsx_rd32(0x405018) & ~0x40000000));
    }
    if (m_flags & 0x200) {
        RSX_QUIESCED(rsx_get_device()->m_graph->hold(false));
    }
    if (m_flags & 0x80) {
        RSX_QUIESCED(rsx_get_device()->m_graph->hold(true));
    }
    if (--g_rsx_context_count <= 0) {
        rsx_get_device()->m_graph->init_ctx_area();
        rsx_get_device()->m_graph->switch_ctx(0, 0);
    }
}

void rsx_context_destroy(rsx_context *c)
{
    u32 id = c->m_id;
    delete c;
    g_rsx_contexts[id ^ 0x55555555] = 0;
}

void rsx_contexts_destroy()
{
    for (rsx_context **p = g_rsx_contexts; p != g_rsx_contexts + 16; p++) {
        rsx_context *c = *p;
        if (c) {
            u32 id = c->m_id;
            delete c;
            g_rsx_contexts[id ^ 0x55555555] = 0;
        }
    }
}

u64 rsx_context::set_zcull2(u32 i, u32 a, u64 b, u32 offset, u32 c, u32 d, u32 e, u32 f)
{
    rsx_mem_region *r = m_region;
    if (i >= popcount64(r->m_zculls))
        return RSX_ST_ILLEGAL;
    u32 start = r->m_c_start, end = r->m_c_end;
    if (end - start <= offset)
        return RSX_ST_ILLEGAL;
    u32 z = lowest_bit(r->m_zculls);
    u64 io = m_io;
    u32 at = start + offset;
    u32 last = at + ((b >> 6) & 0x7F) * (((b >> 22) & 0x7F) << 12) - 1;
    if (start > last || end <= last)
        return RSX_ST_ILLEGAL;
    rsx_get_device()->m_fifo->pause();
    rsx_get_device()->m_graph->wait_idle();
    volatile u32 *zc = (volatile u32 *)(g_rsx_regs.base + 28 * (z + i) + 0x400620);
    rsx_eieio();
    zc[0] = a;
    rsx_eieio();
    zc[1] = b;
    rsx_eieio();
    zc[2] = at;
    rsx_eieio();
    zc[3] = ((2 * f) & 6) | io;
    rsx_eieio();
    zc[4] = c;
    rsx_eieio();
    zc[5] = d;
    rsx_eieio();
    zc[6] = e;
    rsx_get_device()->m_fifo->resume();
    return 0;
}

u64 rsx_context::set_zcull(u32 i, u32 a, u64 b, u32 offset, u32 c, u32 d, u32 e)
{
    rsx_mem_region *r = m_region;
    if (i >= popcount64(r->m_zculls) || (u32)r->m_c_end - (u32)r->m_c_start <= offset)
        return RSX_ST_ILLEGAL;
    u32 z = lowest_bit(r->m_zculls);
    u64 vram = rsx_region_lpar(r) - rsx_get_device()->m_bus->vram_base();
    r = m_region;
    u32 start = r->m_c_start;
    u32 at = offset + start;
    u32 last = at + ((b >> 6) & 0x7F) * (((b >> 22) & 0x7F) << 12) - 1;
    if (start > last || last >= (u32)r->m_c_end)
        return RSX_ST_ILLEGAL;
    rsx_get_device()->m_fifo->pause();
    rsx_get_device()->m_graph->wait_idle();
    volatile u32 *zc = (volatile u32 *)(g_rsx_regs.base + 28 * (z + i) + 0x400620);
    rsx_eieio();
    zc[0] = a;
    rsx_eieio();
    zc[1] = b;
    rsx_eieio();
    zc[2] = at;
    rsx_eieio();
    zc[3] = vram;
    rsx_eieio();
    zc[4] = c;
    rsx_eieio();
    zc[5] = d;
    rsx_eieio();
    zc[6] = e;
    rsx_driver_device()->m_fifo->resume();
    return 0;
}

u64 rsx_context::set_tile(u32 i, u64 offset, u64 limit, u32 pitch, u64 comp)
{
    u32 size;
    if (offset & 0x80000000)
        size = m_io_size;
    else
        size = m_region->m_end - m_region->m_lpar_address;
    u32 page = (offset >> 16) & 0x7FFF;
    if (page << 16 >= size)
        return RSX_ST_ILLEGAL;
    rsx_mem_region *r = m_region;
    if (i >= popcount64(r->m_tiles))
        return RSX_ST_ILLEGAL;
    u32 vram = (rsx_region_lpar(r) - rsx_get_device()->m_bus->vram_base()) >> 16;
    u32 hi = vram + (offset >> 16);
    if ((long)offset & 0x80000000)
        hi = page + (m_io >> 16);
    u32 tile_offset = (u16)offset | (hi << 16);
    u32 lhi = vram + ((limit >> 16) & 0xFFFF);
    if (limit & 0x80000000)
        lhi = ((limit >> 16) & 0x7FFF) + (m_io >> 16);
    u32 tile_limit = (u16)limit | (lhi << 16);
    u32 kind = (comp >> 26) & 0xF;
    u32 tile_comp;
    if (kind <= 12 && ((1UL << kind) & 0x1D80) != 0) {
        rsx_eieio();
        r = m_region;
        u32 base = r->m_b_start;
        u32 count = r->m_b_end - base;
        u32 unit = ((rsx_reg(0x100200) << 7) & 0x180) + 128;
        if (unit * (comp & 0x1FFF) >= count)
            return RSX_ST_ILLEGAL;
        u32 end = (comp >> 13) & 0x1FFF;
        if (unit * end >= count)
            return RSX_ST_ILLEGAL;
        tile_comp = (comp & 0xFC000000) | (((u16)(base / unit) + (comp & 0x1FFF)) & 0x1FFF)
                    | (((base / unit) + end) << 13 & 0x3FFE000);
    } else
        tile_comp = comp;
    rsx_driver_device()->m_fifo->pause();
    u32 t = lowest_bit(m_region->m_tiles) + i;
    u64 o = 16 * t, o4 = 4 * t;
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
    do {
        rsx_get_device()->m_graph->wait_idle();
        rsx_eieio();
        rsx_reg(0x100608 + o) = pitch;
        rsx_eieio();
        rsx_reg(0x400D08 + o) = pitch;
        rsx_eieio();
        rsx_reg(0x406908 + o) = pitch;
        rsx_eieio();
        rsx_reg(0x100604 + o) = tile_limit;
        rsx_eieio();
        rsx_reg(0x400D04 + o) = tile_limit;
        rsx_eieio();
        rsx_reg(0x406904 + o) = tile_limit;
        rsx_eieio();
        rsx_reg(0x100700 + o4) = tile_comp;
        rsx_eieio();
        rsx_reg(0x400E00 + o4) = tile_comp;
        rsx_eieio();
        rsx_reg(0x4068C0 + o4) = tile_comp;
        rsx_eieio();
        rsx_reg(0x100600 + o) = tile_offset;
        rsx_eieio();
        rsx_reg(0x400D00 + o) = tile_offset;
        rsx_eieio();
        rsx_reg(0x406900 + o) = tile_offset;
        rsx_eieio();
    } while (rsx_reg(0x400D08 + o) != rsx_reg(0x100608 + o)
             || rsx_reg(0x400D00 + o) != rsx_reg(0x100600 + o)
             || rsx_reg(0x400E00 + o4) != rsx_reg(0x100700 + o4));
    rsx_driver_device()->m_fifo->resume();
    return 0;
}

void rsx_contexts_post(u32 bit, u32 mask)
{
    u32 b = 1 << bit;
    for (u32 n = 0; n < 16; n++) {
        rsx_context *c = g_rsx_contexts[n];
        if (c == 0 || ((1 << n) & mask) == 0)
            continue;
        if (c->m_no_irq) {
            u32 *info = (u32 *)c->m_info;
            if ((b & info[1200]) == 0)
                continue;
            info[1199] |= b;
            rsx_eic_raise(rsx_get_device()->m_eic, c->m_slot, 7);
        } else {
            u32 *info = (u32 *)c->m_info;
            u32 v = info[1199] | b;
            info[1199] = v;
            if ((v & info[1200]) == 0)
                continue;
            rsx_eic_raise(rsx_get_device()->m_eic, c->m_slot, 7);
        }
    }
}
