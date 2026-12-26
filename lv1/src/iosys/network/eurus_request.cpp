#define GELIC_INIT
#include "gelic.h"
#include "eurus_request.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

void *eurus_request::operator new(unsigned long, const eurus_nothrow &) throw()
{
    return g_eurus_cmd->allocate();
}

void eurus_request::operator delete(void *p)
{
    g_eurus_cmd->release(p);
}

int eurus_request::prepare(u16 command, u8 *data, u16 len)
{
    eurus_buffer *b = g_eurus_buffer_pool->get_command_buffer();
    m_buffer = b;
    int rc = -9;
    if (b != 0) {
        eurus_cmd_frame f(b, command, data, len);
        rc = 0;
        m_command = command;
        m_data = data;
    }
    return rc;
}

static inline void put_le32(u8 *p, u32 v)
{
    *(u32 *)p = le32(v);
}

static inline u32 load_le32(const u32 *p)
{
    u32 r;
    __asm__ volatile("lwbrx %0,0,%1" : "=&r"(r) : "r"(p), "m"(*p));
    return r;
}

static inline void to_le32(u32 *p)
{
    *p = le32(*p);
}

void eurus_request::cmd_1103(u32 a, u32 b, u32 c)
{
    u8 buf[24] = { 0 };
    u8 *p = buf;
    put_le32(p + 12, a);
    put_le32(p + 16, b);
    put_le32(p + 20, c);
    build(0x1103, p, 24);
}

void eurus_request::cmd_112d()
{
    u8 buf[20] = { 0 };
    u8 *p = buf;
    *(u32 *)(p + 12) = 0;
    put_le32(p + 16, 2);
    build(0x112D, p, 20);
}

void eurus_request::cmd_1101(u32 a, u32 b)
{
    u8 buf[24] = { 0 };
    u8 *p = buf;
    put_le32(p + 12, a);
    put_le32(p + 16, b);
    build(0x1101, p, 24);
}

void eurus_request::cmd_1025(u8 a)
{
    u8 p[16] = { 0 };
    p[12] = a;
    build(0x1025, p, 16);
}

void eurus_request::cmd_01ed(u64 a)
{
    u8 p[23] = { 0 };
    *(u32 *)(p + 12) = 0;
    p[16] = 1;
    p[17] = 2;
    p[18] = 0xFF;
    if (a == 1) {
        p[19] = 4;
        p[22] = 4;
    } else {
        p[19] = 22;
        p[22] = 22;
    }
    p[20] = 4;
    p[21] = 10;
    build(0x1ED, p, 23);
}

void eurus_request::cmd_1123()
{
    u8 p[12] = { 0 };
    build(0x1123, p, 12);
}

void eurus_request::cmd_1129(u32 a, u32 b)
{
    u8 buf[20] = { 0 };
    u8 *p = buf;
    put_le32(p + 12, a);
    put_le32(p + 16, b);
    build(0x1129, p, 20);
}

void eurus_request::cmd_01fb()
{
    u8 p[16] = { 0 };
    build(0x1FB, p, 16);
}

void eurus_request::cmd_110d()
{
    u8 buf[140];
    u8 *p = buf;
    memset_stub(p, 0, 140);
    u32 *w = (u32 *)p;
    w[6] = le32(0xFFFFFFFF);
    w[7] = le32(0xFFFFFFFF);
    w[8] = le32(0xFFFFFFFF);
    w[9] = le32(0xFFFFFFFF);
    w[10] = le32(0xFFFFFFFF);
    w[11] = le32(0xFFFFFFFF);
    w[12] = le32(4);
    w[13] = le32(0xFFFFFFFF);
    build(0x110D, p, 140);
}

void eurus_request::cmd_1041(u64 mac)
{
    u8 p[18] = { 0 };
    u64 m = mac << 16;
    __builtin_memcpy(p + 12, &m, 6);
    build(0x1041, p, 18);
}

void eurus_request::cmd_1031(u8 a)
{
    u8 p[14] = { 0 };
    p[12] = a;
    build(0x1031, p, 14);
}

void eurus_request::cmd_110b(u32 a, u32 b)
{
    u8 buf[24] = { 0 };
    u8 *p = buf;
    u32 *one = (u32 *)(p + 12);
    *one = 1;
    *one = load_le32(one);
    *(u32 *)(p + 16) = load_le32(&a);
    *(u32 *)(p + 20) = load_le32(&b);
    build(0x110B, p, 24);
}

static inline void to_le16(u16 *p)
{
    u16 r;
    __asm__ volatile("lhbrx %0,0,%1" : "=&r"(r) : "r"(p), "m"(*p));
    *p = r;
}
static inline void set_le16(u8 *b, u16 v)
{
    u16 *p = (u16 *)b;
    *p = v;
    to_le16(p);
}

void eurus_request::cmd_1109(u8 kind, u32 a, u16 b, u16 c, u16 d)
{
    u8 p[34] = { 0 };
    p[26] = kind;
    set_le16(p + 12, 1);
    switch (kind) {
    case 0:
        set_le16(p + 22, 10);
        break;
    case 1:
        set_le16(p + 14, a);
        set_le16(p + 16, b);
        set_le16(p + 24, c);
        set_le16(p + 18, d);
        if (a == 0)
            *(u16 *)(p + 20) = 6;
        else
            *(u16 *)(p + 20) = 2;
        to_le16((u16 *)(p + 20));
        p[29] = 0xFF;
        *(u16 *)(p + 32) = 0xFFFF;
        p[28] = 0xFF;
        *(u16 *)(p + 30) = 0xFFFF;
        break;
    }
    build(0x1109, p, 34);
}

void eurus_request::cmd_1115_a(u32 a, bool b)
{
    u8 buf[28] = { 0 };
    u8 *p = buf;
    u32 *flag = (u32 *)(p + 24);
    put_le32(p + 20, a);
    *flag = 0;
    put_le32(p + 12, 13);
    if (!b) {
        *flag = 1;
        to_le32(flag);
    }
    build(0x1115, p, 28);
}

void eurus_request::cmd_1115_b(u32 a, bool b)
{
    u8 buf[28] = { 0 };
    u8 *p = buf;
    u32 *flag = (u32 *)(p + 24);
    put_le32(p + 20, a);
    *flag = 0;
    put_le32(p + 12, 12);
    if (b) {
        *flag = 1;
        to_le32(flag);
    }
    build(0x1115, p, 28);
}

void eurus_request::cmd_1115_c(u32 a, bool b)
{
    u8 buf[28] = { 0 };
    u8 *p = buf;
    u32 *flag = (u32 *)(p + 24);
    put_le32(p + 20, a);
    *flag = 0;
    put_le32(p + 12, 15);
    if (b) {
        *flag = 1;
        to_le32(flag);
    }
    build(0x1115, p, 28);
}

void eurus_request::cmd_1115_d(u32 a, u32 b)
{
    u8 buf[28] = { 0 };
    u8 *p = buf;
    put_le32(p + 12, 11);
    put_le32(p + 20, a);
    put_le32(p + 24, b);
    build(0x1115, p, 28);
}

void eurus_request::cmd_0029()
{
    u8 b[14] = { 0 };
    u64 ch = g_eurus->m_mac;
    if (ch == (u64)-1) {
        b[12] = 1;
        b[13] = 1;
    } else {
        u8 k = ch >> 40;
        u8 v;
        if (k == 0)
            v = 2;
        else if (k == 2)
            v = 1;
        else
            return;
        b[12] = v;
        b[13] = v;
    }
    build(41, b, 14);
}

void eurus_request::cmd_1121(u32 a, u32 b, u32 c)
{
    u8 buf[28] = { 0 };
    u8 *p = buf;
    put_le32(p + 12, a);
    put_le32(p + 20, b);
    put_le32(p + 24, c);
    build(0x1121, p, 28);
}

void eurus_request::cmd_111d(u32 a, u32 b)
{
    u8 buf[20] = { 0 };
    u8 *p = buf;
    put_le32(p + 12, a);
    put_le32(p + 16, b);
    build(0x111D, p, 20);
}
