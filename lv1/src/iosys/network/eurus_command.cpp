#include "spin_lock.h"
#include "unit_static.h"

typedef unsigned char u8;
typedef unsigned short u16;

static inline u32 le32(u32 x)
{
    u32 r;
    __asm__("rotlwi %0,%1,8\n\trlwimi %0,%1,24,0,7\n\trlwimi %0,%1,24,16,23" : "=&r"(r) : "r"(x));
    return r;
}

static inline u32 crc32_byte(u32 crc, u8 b)
{
    u32 c = ((crc >> 24) ^ b) << 24;
    for (int i = 0; i < 8; i++) {
        if ((int)c < 0)
            c = (c << 1) ^ 0x04C11DB7;
        else
            c <<= 1;
    }
    return c ^ (crc << 8);
}

static inline u32 crc32(const u8 *p, u64 n)
{
    u32 crc = 0;
    for (u64 i = 0; i < n; i++)
        crc = crc32_byte(crc, p[i]);
    return crc;
}

struct eurus_driver {
    char m_pad[24];
    spin_lock m_lock;
};
extern eurus_driver *g_eurus_driver;

struct eurus_buffer {
    u64 m_data;
    u64 m_cur;
    u64 m_10;
    u8 m_free;
    char m_pad[7];
};

class eurus_buffer_owner {
public:
    __attribute__((used)) virtual ~eurus_buffer_owner();
};

inline eurus_buffer_owner::~eurus_buffer_owner()
{
}

class eurus_buffer_pool : public eurus_buffer_owner {
public:
    __attribute__((used)) virtual ~eurus_buffer_pool();

    eurus_buffer *get_command_buffer();
    void put_buffer(eurus_buffer *b);
    eurus_buffer *get_event_buffer();
    eurus_buffer_pool(int *status);

    char m_pad[0x18];
    eurus_buffer *m_buffers;
    char m_pad2[0x10];
    u64 m_memory;
};

inline eurus_buffer_pool::~eurus_buffer_pool()
{
}

eurus_buffer *eurus_buffer_pool::get_command_buffer()
{
    eurus_buffer *r = 0;
    spin_lock::lock g(&g_eurus_driver->m_lock);
    for (int i = 0; i < 6; i++) {
        eurus_buffer *b = &m_buffers[i];
        if (b->m_free) {
            b->m_free = 0;
            r = b;
            break;
        }
    }
    return r;
}

void eurus_buffer_pool::put_buffer(eurus_buffer *b)
{
    spin_lock::lock g(&g_eurus_driver->m_lock);
    u64 i = (u32)((u64)((char *)b - (char *)m_buffers) / sizeof(eurus_buffer));
    u64 mem = m_memory;
    eurus_buffer *e = &m_buffers[i];
    e->m_free = 1;
    e->m_data = mem + i * 1536;
    e->m_cur = i * 1536 + m_memory;
}

eurus_buffer *eurus_buffer_pool::get_event_buffer()
{
    eurus_buffer *r = 0;
    spin_lock::lock g(&g_eurus_driver->m_lock);
    eurus_buffer *base = m_buffers;
    for (u64 off = 6 * sizeof(eurus_buffer); off < 16 * sizeof(eurus_buffer); off += sizeof(eurus_buffer)) {
        eurus_buffer *b = (eurus_buffer *)((char *)base + off);
        if (b->m_free) {
            b->m_free = 0;
            r = b;
            return r;
        }
    }
    return r;
}

struct eurus_frame {
    u8 m_dst[6];
    u8 m_src[6];
    u16 m_length;
    u8 m_snap[8];
    u8 m_header[4];
    u8 m_26;
    u8 m_27;
    u32 m_command;
    u32 m_crc;
    union {
        u8 m_body[16];
        struct {
            u32 m_kind;
            u32 m_40;
            u32 m_size;
            u32 m_body_crc;
        } __attribute__((packed));
    };
    u8 m_payload[1];
} __attribute__((packed));

struct snap8 { u8 b[8]; } __attribute__((packed));
struct hdr4 { u8 b[4]; } __attribute__((packed));
extern const snap8 g_eurus_snap;
extern const hdr4 g_eurus_header;
extern const u32 g_eurus_config[26];

class eurus_frame_builder {
public:
    eurus_buffer *m_buf;
    eurus_frame *m_frame;

    void start(eurus_buffer *b);
    eurus_frame_builder(eurus_buffer *b, u64 dst, u64 src);
    ~eurus_frame_builder();
    u64 finish(u32 command);
    int finish_config(u32 command);

    void finish_header(u32 command)
    {
        __builtin_memcpy(m_frame->m_snap, &g_eurus_snap, 8);
        m_buf->m_cur += 8;
        __builtin_memcpy(m_frame->m_header, &g_eurus_header, 4);
        m_buf->m_cur += 4;
        m_frame->m_26 = 0;
        m_frame->m_27 = 0;
        m_frame->m_command = le32(command);
        u64 cur = m_buf->m_cur + 12;
        m_buf->m_cur = cur;
        m_frame->m_length = (u16)cur - (u16)m_buf->m_data - 14;
        m_frame->m_crc = le32(crc32((u8 *)m_frame, 32));
    }
};

void eurus_put_dst(eurus_buffer *b, u64 mac);
void eurus_put_src(eurus_buffer *b, u64 mac);
void eurus_dma_sync(void *dev, void *p, u64 n);
extern void *g_eurus_dma;
extern u64 g_eurus_bytes;

void eurus_frame_builder::start(eurus_buffer *b)
{
    eurus_frame *f = (eurus_frame *)b->m_data;
    m_buf = b;
    m_frame = f;
}

eurus_frame_builder::~eurus_frame_builder()
{
}

eurus_frame_builder::eurus_frame_builder(eurus_buffer *b, u64 dst, u64 src)
    : m_buf(b), m_frame((eurus_frame *)b->m_data)
{
    eurus_put_dst(b, src);
    eurus_put_src(m_buf, dst);
    m_buf->m_cur += 12;
}

u64 eurus_frame_builder::finish(u32 command)
{
    eurus_dma_sync(g_eurus_dma, m_frame->m_body, 16);
    g_eurus_bytes += 16;
    m_buf->m_cur += 16;
    u64 size = le32(m_frame->m_size);
    eurus_dma_sync(g_eurus_dma, m_frame->m_payload, size);
    g_eurus_bytes += size;
    m_buf->m_cur += size;
    finish_header(command);
    return size + 16;
}

int eurus_frame_builder::finish_config(u32 command)
{
    eurus_frame *f = m_frame;
    u32 *p = (u32 *)f->m_payload;
    u32 *w = p;
    *w++ = le32(0xA0000000);
    *w++ = le32(1);
    for (int i = 0; i < 26; i++)
        *w++ = le32(g_eurus_config[i]);
    *w = le32(crc32((u8 *)p, 112));
    m_frame->m_kind = le32(5);
    m_frame->m_40 = le32(0);
    m_frame->m_size = le32(112);
    m_frame->m_body_crc = crc32(m_frame->m_body, 12);
    m_buf->m_cur += 132;
    finish_header(command);
    return 0;
}

#include "heap.h"
#include "iosys_ioif.h"

extern char g_gelic_rx_descr_vtable[] __asm__("_ZTV14gelic_rx_descr");
extern char g_gelic_tx_descr_vtable[] __asm__("_ZTV14gelic_tx_descr");

struct pool_descr {
    void *m_vtable;
    u32 *m_hw;
    u64 m_buffer;
    u32 m_bus;
};

eurus_buffer_pool::eurus_buffer_pool(int *status)
{
    char *self = (char *)this;
    stockpile *pool = t_page_pool;
    *(u64 *)(self + 64) = 0;
    *(u64 *)(self + 8) = 0;
    *(u64 *)(self + 16) = 0;
    *(u32 *)(self + 24) = 0;
    *(u64 *)(self + 40) = 0;
    u64 mem = (u64)allocate_pages(pool, 15);
    *(u64 *)(self + 16) = mem;
    if (mem == 0) {
        *status = -2;
        return;
    }
    int rc = get_ioif()->device(0)->map_reserved(0x8000, (u64 *)(self + 16),
                                                 (iosys_mapped_region **)(self + 8), 12,
                                                 0xE000000000000000UL);
    *status = rc;
    if (rc != 0) {
        free_pages(pool, *(u64 *)(self + 16), 15);
        return;
    }
    iosys_mapped_region *m = *(iosys_mapped_region **)(self + 8);
    mem = *(u64 *)(self + 16);
    m_buffers = (eurus_buffer *)(mem + 0x7200);
    m_memory = mem + 0x1000;
    *(u64 *)(self + 48) = mem + 0x7000;
    *(u64 *)(self + 40) = m->m_region->m_base + m->m_offset;
    *(u64 *)(self + 64) = mem;
    pool_descr *d = (pool_descr *)(mem + 0x7400);
    *(pool_descr **)(self + 72) = d;
    for (u32 i = 0; i != 16; i++, d++) {
        eurus_buffer *b = &m_buffers[i];
        b->m_data = m_memory + i * 1536;
        b->m_free = 1;
        b->m_10 = (u64)d;
        b->m_cur = m_memory + i * 1536;
        u64 hw = *(u64 *)(self + 48) + i * 32;
        if (d != 0) {
            d->m_vtable = (i <= 5 ? g_gelic_tx_descr_vtable : g_gelic_rx_descr_vtable) + 16;
            d->m_hw = (u32 *)hw;
            d->m_bus = hw - *(u64 *)(self + 16) + *(u64 *)(self + 40);
        }
        u32 *h = d->m_hw;
        for (int j = 0; j < 8; j++)
            h[j] = 0;
        h[3] = (h[3] & 0x0FFFFFFF) | 0xA0000000;
    }
}
