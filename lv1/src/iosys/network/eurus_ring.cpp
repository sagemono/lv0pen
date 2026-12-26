#include "gelic.h"
#include "cellos_std.h"

eurus_ring::eurus_ring()
    : m_head(0), m_tail(0), m_slots(0), m_count(0)
{
}

int eurus_ring::init(u32 *mem, u64 size)
{
    if (mem == 0)
        return -17;
    m_tail = mem + 1;
    m_count = (size - 8) / 64;
    m_slots = (eurus_event *)(mem + 2);
    m_head = mem;
    mem[0] = 0;
    mem[1] = 0;
    return 0;
}

void eurus_ring::reset()
{
    m_slots = 0;
    m_head = 0;
    m_tail = 0;
    m_count = 0;
}

bool eurus_ring::ready()
{
    return m_slots != 0;
}

struct eurus_frame_len {
    u8 m_head[12];
    u32 m_len;
} __attribute__((packed));

int eurus_ring::push(const u8 *frame)
{
    if (m_slots == 0)
        return -16;
    u32 t = *m_tail;
    u32 len = le32(((const eurus_frame_len *)frame)->m_len);
    eurus_event *dst = &m_slots[t];
    if ((u32)(t + 1) % m_count == *m_head)
        return -2;
    if (len > 44)
        len = 44;
    memcpy_stub(dst, frame, (u64)len + 20);
    *m_tail = (u32)(*m_tail + 1) % m_count;
    return 0;
}

int eurus_ring::pop(u8 *out)
{
    u32 h = *m_head;
    if (m_count <= h)
        return -16;
    int t = *m_tail;
    if (t == (int)h)
        return -6;
    struct eight { u8 b[8]; };
    u8 *e = m_slots[h].bytes;
    *(eight *)out = *(eight *)e;
    e = m_slots[*m_head].bytes;
    *(eight *)e = eight();
    *m_head = (u32)(*m_head + 1) % m_count;
    return 0;
}
