#include "hvcall.h"
#include "console.h"

class southbridge;

extern southbridge *g_southbridges[];

class southbridge {
public:
    char *m_base;
    int m_id;
    bool m_trace;

    southbridge(int id, char *base);
    virtual ~southbridge() { g_southbridges[m_id] = 0; }

    void write32_inline(u64 off, u32 v)
    {
        *(volatile u32 *)(m_base + off) = v;
        __asm__ volatile("sync" ::: "memory");
        if (m_trace)
            trace_write(off, 4, v);
    }
    u32 read32_inline(u64 off)
    {
        u32 v = *(volatile u32 *)(m_base + off);
        __asm__ volatile("sync" ::: "memory");
        if (m_trace)
            trace_read(off, 4, v);
        return v;
    }

    virtual void write32(u64 off, u32 v) { write32_inline(off, v); }
    virtual u32 read32(u64 off) { return read32_inline(off); }
    virtual void write16(u64 off, unsigned short v)
    {
        *(volatile unsigned short *)(m_base + off) = v;
        if (m_trace)
            trace_write(off, 2, v);
    }
    virtual unsigned short read16(u64 off)
    {
        unsigned short v = *(volatile unsigned short *)(m_base + off);
        if (m_trace)
            trace_read(off, 2, v);
        return v;
    }
    virtual void write8(u64 off, unsigned char v)
    {
        *(volatile unsigned char *)(m_base + off) = v;
        if (m_trace)
            trace_write(off, 1, v);
    }
    virtual unsigned char read8(u64 off)
    {
        unsigned char v = *(volatile unsigned char *)(m_base + off);
        if (m_trace)
            trace_read(off, 1, v);
        return v;
    }
    virtual void trace_write(u64 off, u64 size, u64 v);
    virtual void trace_read(u64 off, u64 size, u64 v);
};

void southbridge::trace_write(u64 off, u64 size, u64 v)
{
    console_puts("SB#");
    put_long(m_id);
    g_console.set_base(16);
    console_puts(": write 0x");
    put_long(off);
    console_puts(" ");
    put_long(v);
    g_console.set_base(10);
    console_puts(", (");
    put_long(size);
    console_puts(" bytes)\n");
}

void southbridge::trace_read(u64 off, u64 size, u64 v)
{
    console_puts("SB#");
    put_long(m_id);
    g_console.set_base(16);
    console_puts(": read 0x");
    put_long(off);
    console_puts(" ");
    put_long(v);
    g_console.set_base(10);
    console_puts(", (");
    put_long(size);
    console_puts(" bytes)\n");
}

southbridge::southbridge(int id, char *base)
    : m_id(id), m_trace(false)
{
    g_southbridges[id] = this;
    m_base = base;
    write32_inline(0x80300, 8);
    u32 v = read32_inline(0x80310);
    write32_inline(0x80310, v & ~8u);
    write32_inline(0x800CC, 0);
    write32_inline(0x800D4, 0);
}
