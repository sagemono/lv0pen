#include "rsx_driver.h"
#include "lpar.h"

#define RSX_FILE "bus/ioif0.cc"

class rsx_ioif0_bus : public rsx_bus {
public:
    u32 m_chip;
    bool m_detected;
    u64 m_10;
    u64 m_regs;
    u64 m_vram;
    u64 m_io;
    u32 m_regs_size;
    u32 m_vram_size;
    u32 m_io_size;

    rsx_ioif0_bus()
    {
        m_vram = 0x28080000000UL;
        m_io = 0x28002000000UL;
        m_regs_size = 0x2000000;
        m_vram_size = 0x10000000;
        m_detected = false;
        m_10 = 0x28000000000UL;
        m_regs = 0x28000000000UL;
        g_rsx_bus = this;
        __asm__ volatile("eieio");
        *(volatile u32 *)(m_regs + 0x88100) = ~0U;
        __asm__ volatile("eieio");
        detect();
    }
    ~rsx_ioif0_bus()
    {
        rsx_wr32(0x88140, 0);
        m_10 = 0;
        m_regs = 0;
        m_vram = 0;
        m_io = 0;
        m_regs_size = 0;
        m_vram_size = 0;
    }
    bool detected() { return m_detected; }
    u32 chip() { return m_chip; }
    const char *name() { return "rsx ioif0 bus"; }
    void init();
    void v6() { }
    void handle_interrupt();
    void detect();
    u64 regs_base() { return m_regs; }
    u32 regs_size() { return m_regs_size; }
    u64 vram_base() { return m_vram; }
    u32 vram_size() { return m_vram_size; }
    u64 v13() { return m_io; }
    u32 v14() { return m_io_size; }
    u64 attribute(u64 a, u64 index, u64 value, u64 d, u64 e);
    u32 read32(u32 off);
    void write32(u32 off, u32 v)
    {
        rsx_eieio();
        *(volatile u32 *)(m_regs + off) = v;
        rsx_eieio();
    }
    u32 modify32(u32 off, u32 mask, u32 v)
    {
        u32 w = (read32(off) & mask) | v;
        write32(off, w);
        return w;
    }

    static rsx_ioif0_bus *g_rsx_bus;
};
rsx_ioif0_bus *rsx_ioif0_bus::g_rsx_bus;

void rsx_ioif0_bus_destroy()
{
    rsx_ioif0_bus *b = rsx_ioif0_bus::g_rsx_bus;
    if (b) {
        delete b;
        rsx_ioif0_bus::g_rsx_bus = 0;
    }
}

void rsx_ioif0_set_clock_ratio()
{
    int num = 155850000, den = 15625000;
    int i = 0;
    do {
        num /= 2;
        den /= 2;
        i++;
    } while ((num & 1) == 0 && i != 3);
    while (num % 5 == 0 && den % 5 == 0) {
        num /= 5;
        den /= 5;
    }
    while (num > 131070 || den > 131070) {
        num /= 2;
        den /= 2;
    }
    if (num > 0xFFFF || den > 0xFFFF) {
        num = (num + 1) / 2;
        den = (den + 1) / 2;
    }
    RSX_ASSERT(num != 0, 304);
    rsx_wr32(0x9200, num);
    rsx_wr32(0x9210, den);
#define SET(b)  rsx_wr32(0x88140, rsx_rd32(0x88140) | (b))
    SET(0x80000000); SET(0x40000000); SET(0x20000000); SET(0x10000000);
    SET(0x8000000); SET(0x4000000); SET(0x2000000); SET(0x1000000);
    SET(0x800000); SET(0x400000); SET(0x200000); SET(0x100000);
    SET(0x80000); SET(0x20000); SET(0x10000);
    SET(0x8000); SET(0x4000); SET(0x2000); SET(0x1000);
    SET(0x800); SET(0x400); SET(0x200); SET(0x100);
    SET(0x80); SET(0x40); SET(0x20); SET(8); SET(4); SET(2); SET(1);
#undef SET
}

void rsx_ioif0_bus::detect()
{
    if ((read32(4) & 1) == 0) {
        u32 v = read32(0x88400);
        write32(4, 0x01000001);
        RSX_ASSERT(read32(4) == 0x01000001, 133);
        RSX_ASSERT(((v << 24) | ((v << 8) & 0xFF0000) | (((v >> 16) & 0xFF) << 8) | (v >> 24))
                   == read32(0x88400), 137);
    }
    u32 boot = read32(0);
    switch (boot + rsx_chip_revision()) {
    case 0xE4D000A1: m_chip = 0; break;
    case 0xE4D000A2: m_chip = 1; break;
    case 0xE4D000B1: m_chip = 2; break;
    case 0xE4D000B2: m_chip = 3; break;
    case 0xE4D000B3: m_chip = 4; break;
    case 0xE4D000B4: m_chip = 5; break;
    case 0xE4D000B5: m_chip = 6; break;
    case 0xE4D000B6: m_chip = 7; break;
    case 0xE4D000B7: m_chip = 8; break;
    case 0xE4D000B8: m_chip = 9; break;
    case 0xE4D000B9: m_chip = 10; break;
    case 0xE4D000BA: m_chip = 11; break;
    case 0xE4D000BB: m_chip = 12; break;
    case 0xE4D000BC: m_chip = 13; break;
    case 0xE4D000BD: m_chip = 14; break;
    case 0xE4D000BE: m_chip = 15; break;
    case 0xE4D000BF: m_chip = 16; break;
    case 0xE4D000C1: m_chip = 17; break;
    case 0xE4D000C2: m_chip = 18; break;
    case 0xE4D000C3: m_chip = 19; break;
    case 0xE4D000C4: m_chip = 20; break;
    case 0xE4D000C5: m_chip = 21; break;
    case 0xE4D000C6: m_chip = 22; break;
    case 0xE4D000C7: m_chip = 23; break;
    case 0xE4D000C8: m_chip = 24; break;
    case 0xE4D000C9: m_chip = 25; break;
    case 0xE4D000CA: m_chip = 26; break;
    case 0xE4D000CB: m_chip = 27; break;
    case 0xE4D000CC: m_chip = 28; break;
    case 0xE4D000CD: m_chip = 29; break;
    case 0xE4D000CE: m_chip = 30; break;
    case 0xE4D000CF: m_chip = 31; break;
    case 0xE4D000D1: m_chip = 32; break;
    case 0xE4D000D2: m_chip = 33; break;
    case 0xE4D000D3: m_chip = 34; break;
    case 0xE4D000D4: m_chip = 35; break;
    case 0xE4D000D5: m_chip = 36; break;
    case 0xE4D000D6: m_chip = 37; break;
    case 0xE4D000D7: m_chip = 38; break;
    case 0xE4D000D8: m_chip = 39; break;
    case 0xE4D000D9: m_chip = 40; break;
    case 0xE4D000DA: m_chip = 41; break;
    case 0xE4D000DB: m_chip = 42; break;
    case 0xE4D000DC: m_chip = 43; break;
    case 0xE4D000DD: m_chip = 44; break;
    case 0xE4D000DE: m_chip = 45; break;
    case 0xE4D000DF: m_chip = 46; break;
    case 0xE4D001A1: m_chip = 47; break;
    case 0xE4D001A2: m_chip = 48; break;
    case 0xE4D001A3: m_chip = 49; break;
    case 0xE4D001A4: m_chip = 50; break;
    case 0xE4D001A5: m_chip = 51; break;
    case 0xE4D001A6: m_chip = 52; break;
    case 0xE4D001A7: m_chip = 53; break;
    case 0xE4D001A8: m_chip = 54; break;
    case 0xE4D001A9: m_chip = 55; break;
    case 0xE4D001AA: m_chip = 56; break;
    case 0xE4D001AB: m_chip = 57; break;
    case 0xE4D001AC: m_chip = 58; break;
    case 0xE4D001AD: m_chip = 59; break;
    case 0xE4D001AE: m_chip = 60; break;
    case 0xE4D001AF: m_chip = 61; break;
    case 0xE4D001B1: m_chip = 62; break;
    case 0xE4D001B2: m_chip = 63; break;
    case 0xE4D001B3: m_chip = 64; break;
    case 0xE4D001B4: m_chip = 65; break;
    case 0xE4D001B5: m_chip = 66; break;
    case 0xE4D001B6: m_chip = 67; break;
    case 0xE4D001B7: m_chip = 68; break;
    case 0xE4D001B8: m_chip = 69; break;
    case 0xE4D001B9: m_chip = 70; break;
    case 0xE4D001BA: m_chip = 71; break;
    case 0xE4D001BB: m_chip = 72; break;
    case 0xE4D001BC: m_chip = 73; break;
    case 0xE4D001BD: m_chip = 74; break;
    case 0xE4D001BE: m_chip = 75; break;
    case 0xE4D001BF: m_chip = 76; break;
    case 0xE4D001C1: m_chip = 77; break;
    case 0xE4D001C2: m_chip = 78; break;
    case 0xE4D001C3: m_chip = 79; break;
    case 0xE4D001C4: m_chip = 80; break;
    case 0xE4D001C5: m_chip = 81; break;
    case 0xE4D001C6: m_chip = 82; break;
    case 0xE4D001C7: m_chip = 83; break;
    case 0xE4D001C8: m_chip = 84; break;
    case 0xE4D001C9: m_chip = 85; break;
    case 0xE4D001CA: m_chip = 86; break;
    case 0xE4D001CB: m_chip = 87; break;
    case 0xE4D001CC: m_chip = 88; break;
    case 0xE4D001CD: m_chip = 89; break;
    case 0xE4D001CE: m_chip = 90; break;
    case 0xE4D001CF: m_chip = 91; break;
    case 0xE4D002A1: m_chip = 92; break;
    case 0xE4D002A2: m_chip = 93; break;
    case 0xE4D002A3: m_chip = 94; break;
    case 0xE4D002A4: m_chip = 95; break;
    case 0xE4D002A5: m_chip = 96; break;
    case 0xE4D002A6: m_chip = 97; break;
    case 0xE4D002A7: m_chip = 98; break;
    case 0xE4D002A8: m_chip = 99; break;
    case 0xE4D003A1: m_chip = 100; break;
    case 0xE4D003A2: m_chip = 101; break;
    case 0xE4D003A3: m_chip = 102; break;
    case 0xE4D003A4: m_chip = 103; break;
    case 0xE4D003A5: m_chip = 104; break;
    case 0xE4D003A6: m_chip = 105; break;
    case 0xE4D003A7: m_chip = 106; break;
    case 0xE4D003A8: m_chip = 107; break;
    default:
        m_chip = 255;
        break;
    }
    m_detected = true;
}

void rsx_ioif0_bus::handle_interrupt()
{
    rsx_eieio();
    if (rsx_reg(0x88100) & 0x2000000) {
        rsx_device *d = rsx_get_device();
        d->m_events->post(512, rsx_rd32(0x2100), rsx_rd32(0x8825C), rsx_rd32(0x88260), 0, 0);
    }
}

u32 rsx_ioif0_bus::read32(u32 off)
{
    rsx_eieio();
    u32 v = *(volatile u32 *)(m_regs + off);
    rsx_eieio();
    return v;
}

static inline void ioif0_or(u64 off, u32 bits)
{
    rsx_eieio();
    volatile u32 *r = &rsx_reg(off);
    u32 v = *r | bits;
    rsx_eieio();
    *r = v;
}

template <int LO, int W> static inline void ioif0_set(u64 off, u32 v)
{
    union {
        u32 raw;
        rsx_bits<LO, W> b;
    } u;
    rsx_eieio();
    volatile u32 *r = &rsx_reg(off);
    u.raw = *r;
    u.b.f = v;
    rsx_eieio();
    *r = u.raw;
}

void rsx_ioif0_bus::init()
{
    ioif0_or(0x88208, 2);
    ioif0_or(0x88208, 1);
    rsx_eieio();
    rsx_reg(0x8820C) = 0;
    for (u32 i = 0; i < 32; i++) {
        u32 v;
        switch (i) {
        case 9: case 11: case 14: case 17: case 18:
        case 20: case 21: case 22: case 23:
            v = 0x0300F001;
            break;
        case 7:
            v = 0x0301F001;
            break;
        default:
            v = 1;
            break;
        }
        rsx_wr32(0x88280 + 4 * i, v);
    }
    rsx_ioif0_set_clock_ratio();
    ioif0_or(0x884C0, 0x10);
    ioif0_set<5, 3>(0x884C0, 0);
    ioif0_set<8, 3>(0x88208, 1);
    ioif0_set<12, 3>(0x88208, 1);
    ioif0_or(0x88304, 0x20000000);
    ioif0_set<30, 1>(0x88304, 0);
}

u64 rsx_ioif0_bus::attribute(u64, u64 index, u64 value, u64, u64)
{
    bool illegal = t_partition->m_restricted && ((u32)value & 0x7FF) != 1;
    if (illegal)
        return RSX_ST_ILLEGAL;
    switch (index) {
    case 0: case 6: case 7: case 8: case 30: case 31:
        rsx_eieio();
        char *regs = g_rsx_regs.base + 0x88280UL;
        *(volatile u32 *)(regs + (u32)(4 * index)) = value;
        return 0;
    }
    return RSX_ST_UNSUPPORTED;
}

rsx_bus *rsx_ioif0_bus_create()
{
    RSX_ASSERT(rsx_ioif0_bus::g_rsx_bus == 0, 47);
    rsx_ioif0_bus::g_rsx_bus = new (std::nothrow) rsx_ioif0_bus;
    RSX_ASSERT(rsx_ioif0_bus::g_rsx_bus != 0, 50);
    return rsx_ioif0_bus::g_rsx_bus;
}
