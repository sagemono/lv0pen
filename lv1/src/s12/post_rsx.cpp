#include "rsx_driver.h"
#include "console.h"
#include "loader_param.h"
#include "cpu.h"

#define RSX_FILE "post/post_rsx.cc"

struct rsx_rom {
    u32 m_version;
    char pad4[160];
    u32 m_field_count;
    u32 m_168;
    u32 m_entry_count;
    u32 m_block_count;
};

struct rsx_rom_field {
    char m_name[32];
    u32 m_high;
    u32 m_low;
    u32 m_id;
};

#define RSX_ROM_FIELD_FUSE      1
#define RSX_ROM_FIELD_RDCY      4

struct rsx_rom_entry {
    u32 m_high;
    u32 m_low;
    u32 m_id;
};

#define RSX_ROM_NONE    0xFFFFFFFFUL

extern rsx_rom *g_rsx_rom;
extern rsx_rom_entry *g_rsx_rom_entries;
extern rsx_rom_field *g_rsx_rom_fields;
extern char *g_rsx_rom_blocks;
struct rsx_rom_insn;
extern rsx_rom_insn *g_rsx_rom_script;
extern rsx_rom g_rsx_rom_image;
extern u64 g_rsx_rom_regs[0x800];
extern bool g_rsx_rom_read;

extern u64 g_chipid_rev;
extern u64 g_chipid_factory;
extern u64 g_chipid_lot;
extern u64 g_chipid_wafer;
extern u64 g_chipid_wafer_x;
extern u64 g_chipid_wafer_y;
extern u64 g_chipid_ds_line;
extern u64 g_chipid_ds_rev;
extern u64 g_chipid_ds_dut;
extern u64 g_fuse_vid;
extern u64 g_fuse_vidbin;
extern u64 g_fuse_dram;
extern u64 g_fuse_gv;
extern u64 g_fuse_mclkt;
extern u64 g_fuse_svop;
extern u64 g_fuse_svop_enable;
extern u64 g_fuse_pt;
extern u64 g_fuse_svop2;
extern u64 g_fuse_mp;
extern u64 g_rsx_revoffset;

u64 rsx_rom_value_by_name(const char *name)
{
    RSX_ASSERT((u64)g_rsx_rom != RSX_ROM_NONE, 773);
    RSX_ASSERT((u64)g_rsx_rom_fields != RSX_ROM_NONE, 774);

    u32 count = g_rsx_rom->m_field_count;
    for (u32 i = 0; i < count; i++) {
        rsx_rom_field *field = &g_rsx_rom_fields[i];
        u32 same = 0;
        u32 j = 0;
        while (j <= 31) {
            same += field->m_name[j] == name[j];
            if (name[j] == 0) {
                j++;
                if (same == j)
                    return ((u64)field->m_high << 32) | field->m_low;
                continue;
            }
            j++;
        }
    }
    return 0;
}

u64 rsx_rom_value(u64 id)
{
    RSX_ASSERT((u64)g_rsx_rom != RSX_ROM_NONE, 725);
    RSX_ASSERT((u64)g_rsx_rom_fields != RSX_ROM_NONE, 726);

    if ((id & 0x800) != 0)
        return g_rsx_rom_regs[id & 0x7FF];

    u32 count = g_rsx_rom->m_field_count;
    for (u32 i = 0; i < count; i++)
        if (g_rsx_rom_fields[i].m_id == id)
            return g_rsx_rom_fields[i].m_low;

    u32 entries = g_rsx_rom->m_entry_count;
    for (u32 i = 0; i < entries; i++)
        if (g_rsx_rom_entries[i].m_id == id)
            return ((u64)g_rsx_rom_entries[i].m_high << 32) | g_rsx_rom_entries[i].m_low;
    return 0;
}

void rsx_rom_set(u64 id, u64 value)
{
    RSX_ASSERT((u64)g_rsx_rom != RSX_ROM_NONE, 749);
    RSX_ASSERT((u64)g_rsx_rom_fields != RSX_ROM_NONE, 750);

    if ((id & 0x800) != 0) {
        g_rsx_rom_regs[id & 0x7FF] = value;
        return;
    }

    u32 count = g_rsx_rom->m_field_count;
    for (int i = 0; i < count; i++)
        if (g_rsx_rom_fields[i].m_id == id) {
            g_rsx_rom_fields[i].m_low = value;
            g_rsx_rom_fields[i].m_high = value >> 32;
            return;
        }
}

void rsx_read_chipid_rom()
{
    RSX_ASSERT(g_rsx_rom_read == 0, 448);

    g_rsx_revoffset = rsx_rom_value_by_name("g_rsx_revoffset");
    g_chipid_rev = rsx_rom_value_by_name("g_chipid_rev");
    g_chipid_factory = rsx_rom_value_by_name("g_chipid_factory");
    g_chipid_lot = rsx_rom_value_by_name("g_chipid_lot");
    g_chipid_wafer = rsx_rom_value_by_name("g_chipid_wafer");
    g_chipid_wafer_x = rsx_rom_value_by_name("g_chipid_wafer_x");
    g_chipid_wafer_y = rsx_rom_value_by_name("g_chipid_wafer_y");
    g_chipid_ds_line = rsx_rom_value_by_name("g_chipid_ds_line");
    g_chipid_ds_rev = rsx_rom_value_by_name("g_chipid_ds_rev");
    g_chipid_ds_dut = rsx_rom_value_by_name("g_chipid_ds_dut");
    g_fuse_vid = rsx_rom_value_by_name("g_fuse_vid");
    g_fuse_vidbin = rsx_rom_value_by_name("g_fuse_vidbin");
    g_fuse_dram = rsx_rom_value_by_name("g_fuse_dram");
    g_fuse_mclkt = rsx_rom_value_by_name("g_fuse_mclkt");
    g_fuse_gv = rsx_rom_value_by_name("g_fuse_gv");
    g_fuse_svop = rsx_rom_value_by_name("g_fuse_svop");
    g_fuse_svop_enable = rsx_rom_value_by_name("g_fuse_svop_enable");
    g_fuse_pt = rsx_rom_value_by_name("g_fuse_pt");
    g_fuse_svop2 = rsx_rom_value_by_name("g_fuse_svop2");
    g_fuse_mp = rsx_rom_value_by_name("g_fuse_mp");
}

void rsx_read_chipid_fuses()
{
    g_chipid_rev = rsx_fuse_bits(128, 131, 0);
    g_chipid_factory = rsx_fuse_bits(132, 135, 0);
    g_chipid_lot = rsx_fuse_bits(136, 189, 0);
    g_chipid_wafer = rsx_fuse_bits(192, 196, 0);
    g_chipid_wafer_x = rsx_fuse_bits(197, 204, 0);
    g_chipid_wafer_y = rsx_fuse_bits(205, 212, 0);
    g_chipid_ds_line = rsx_fuse_bits(213, 215, 0);
    g_chipid_ds_rev = rsx_fuse_bits(216, 220, 0);
    g_chipid_ds_dut = rsx_fuse_bits(221, 223, 0);

    u64 revision = rsx_fuse_bits(127, 127, 0);
    if (revision != 0) {
        g_fuse_vid = rsx_fuse_bits(96, 101, 1);
        g_fuse_vidbin = 0;
        g_fuse_dram = rsx_fuse_bits(68, 71, 1);
        g_fuse_gv = rsx_fuse_bits(74, 75, 0);
        g_fuse_mclkt = rsx_fuse_bits(73, 73, 1);
        g_fuse_svop = rsx_fuse_bits(122, 123, 1);
        g_fuse_svop_enable = rsx_fuse_bits(121, 121, 1);
        g_fuse_pt = rsx_fuse_bits(114, 115, 0);
        g_fuse_mp = 0;
        g_fuse_svop2 = rsx_fuse_bits(107, 111, 1);
    } else {
        g_fuse_vid = rsx_fuse_bits(32, 37, 1);
        g_fuse_dram = rsx_fuse_bits(4, 7, 1);
        g_fuse_gv = rsx_fuse_bits(10, 11, 0);
        g_fuse_mclkt = rsx_fuse_bits(9, 9, 1);
        g_fuse_svop = rsx_fuse_bits(58, 59, 1);
        g_fuse_svop_enable = rsx_fuse_bits(57, 57, 1);
        g_fuse_pt = rsx_fuse_bits(50, 51, 0);
        g_fuse_mp = 0;
        g_fuse_svop2 = rsx_fuse_bits(43, 47, 1);
    }
}

static inline u32 rom_swap(u32 v)
{
    return (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24);
}

#define RSX_BAR0                0x28000000000UL
#define RSX_FUSE_CTRL           (RSX_BAR0 + 0xC000)
#define RSX_FUSE_DATA           (RSX_BAR0 + 0xC010)

static inline u32 bar_rd32(u64 addr)
{
    __asm__ volatile("eieio");
    return *(volatile u32 *)addr;
}

static inline void bar_wr32(u64 addr, u32 v)
{
    __asm__ volatile("eieio");
    *(volatile u32 *)addr = v;
    __asm__ volatile("eieio");
}

static inline void fuse_wait()
{
    while ((bar_rd32(RSX_FUSE_CTRL) & 1) != 0)
        ;
}

void rsx_rom_load()
{
    if (g_rsx_rom != 0)
        return;

    rsx_rom *rom = &g_rsx_rom_image;
    g_rsx_rom = rom;
    u32 fields = rom_swap(rom->m_field_count);
    u32 entries = rom_swap(rom->m_entry_count);
    u32 blocks = rom_swap(rom->m_block_count);
    u32 version = rom_swap(rom->m_version);
    rsx_rom_field *field = (rsx_rom_field *)(rom + 1);
    g_rsx_rom_fields = field;
    rom->m_168 = rom_swap(rom->m_168);
    rom->m_version = version;
    rom->m_field_count = fields;
    rom->m_entry_count = entries;
    rom->m_block_count = blocks;
    rsx_rom_entry *entry = (rsx_rom_entry *)(field + fields);
    g_rsx_rom_entries = entry;
    char *block = (char *)(entry + entries);
    g_rsx_rom_blocks = block;
    g_rsx_rom_script = (rsx_rom_insn *)(block + blocks * 132);
    RSX_ASSERT(version == 1, 652);

    for (u32 i = 0; i < rom->m_field_count; i++, field++) {
        if (field->m_high == RSX_ROM_FIELD_FUSE) {
            u32 desc = field->m_low;
            u32 reverse = desc & 0x80000000;
            u32 last = desc & 0xFFFF;
            u64 first = (desc >> 16) & 0x7FFF;
            fuse_wait();
            bar_wr32(RSX_FUSE_CTRL, ((u32)first << 16 & 0x7FC00000) | 1);
            fuse_wait();
            u32 w0 = bar_rd32(RSX_FUSE_DATA);
            u32 w1 = bar_rd32(RSX_FUSE_DATA + 4);
            bar_rd32(RSX_FUSE_DATA + 8);
            bar_rd32(RSX_FUSE_DATA + 12);
            u64 v = 0;
            for (u32 k = 0; k < 32; k++)
                v = (v << 1) | ((w0 >> k) & 1);
            for (u32 k = 0; k < 32; k++)
                v = (v << 1) | ((w1 >> k) & 1);
            u32 n = (last & 63) - (first & 63) + 1;
            u64 value = (long)((1 << n) - 1) & (v >> (63 - (last & 63)));
            if (reverse) {
                u32 r = 0;
                for (u32 k = 0; k < n; k++)
                    r = (r << 1) | (((u32)value >> k) & 1);
                value = r;
            }
            field->m_low = value;
            field->m_high = value >> 32;
        } else if (field->m_high == RSX_ROM_FIELD_RDCY) {
            u64 rdcy1 = ~0UL;
            u64 rdcy2 = ~0UL;
            loader_param_table *t = loader_params();
            RSX_ASSERT(t != 0, 697);
            loader_param_get(t, "rsx.rdcy.1", &rdcy1);
            loader_param_get(t, "rsx.rdcy.2", &rdcy2);
            u32 desc = field->m_low;
            u64 v = (desc & 8) ? rdcy2 : rdcy1;
            field->m_high = 0;
            field->m_low = (u8)(v >> (56 - (desc * 8 & 0x38)));
        }
    }
    bar_wr32(RSX_FUSE_CTRL, 0x40000001);
    fuse_wait();
}

struct rsx_rom_insn {
    u64 e : 10;
    u64 d : 12;
    u64 c : 12;
    u64 b : 12;
    u64 a : 12;
    unsigned int op : 6;
};

static inline u64 rom_imm(u32 lo, u32 mid, u32 hi)
{
    return lo | mid << 12 | hi << 24;
}

#define RSX_ROM_REG_LIMIT       0x1FFFFFFUL

enum {
    ROM_LOAD = 1, ROM_STORE = 2, ROM_STORE_IMM = 3, ROM_END = 4,
    ROM_CALL = 5, ROM_RETURN = 6, ROM_SELECT = 7, ROM_ADD = 9,
    ROM_SUB = 10, ROM_SHL = 11, ROM_SHL_IMM = 12, ROM_SHR = 13,
    ROM_SHR_IMM = 14, ROM_MUL = 15, ROM_DIV = 16, ROM_AND = 17,
    ROM_AND_IMM = 18, ROM_OR = 19, ROM_OR_IMM = 20, ROM_XOR = 21,
    ROM_JUMP = 22, ROM_JEQ = 23, ROM_JEQ_IMM = 24, ROM_JNE = 25,
    ROM_JNE_IMM = 26, ROM_JLT = 27, ROM_JLE = 28, ROM_JZ = 29,
    ROM_JNZ = 30, ROM_SEQ = 31, ROM_SEQ_IMM = 32, ROM_SNE = 33,
    ROM_SNE_IMM = 34, ROM_SGT = 35, ROM_SGT_IMM = 36, ROM_SGE = 37,
    ROM_SGE_IMM = 38, ROM_NOT = 39, ROM_BOOL = 41, ROM_ABORT = 43,
    ROM_DELAY = 44,
};

struct rsx_reg_init {
    u32 m_offset;
    u32 m_value;
};
extern rsx_reg_init g_rsx_reg_init[157];

void rsx28_post();

void rsx_post()
{
    RSX_ASSERT(!g_rsx_rom_read, 1366);
    u64 start = rsx_time_base();

    if (bar_rd32(RSX_BAR0 + 4) == 0)
        bar_wr32(RSX_BAR0 + 4, 0x01000001);
    u32 revision;
    if (bar_rd32(RSX_BAR0 + 4) == 0x01000001)
        revision = (bar_rd32(RSX_BAR0) >> 8) & 0xF;
    else
        revision = (bar_rd32(RSX_BAR0) >> 16) & 0xF;

    if (revision <= 2) {
        rsx_rom_load();
        rsx_rom_insn *pc = g_rsx_rom_script;
        RSX_ASSERT((u64)pc != RSX_ROM_NONE, 809);
        rsx_rom_insn *stack[16];
        int depth = 0;
        for (;;) {
            rsx_rom_insn w = *pc;
            u32 op = w.op;
            struct { unsigned int a : 12, b : 12, c : 12, d : 12, e : 10; } i = { w.a, w.b, w.c, w.d, w.e };
            switch (op) {
            case ROM_LOAD: {
                u64 reg = rsx_rom_value(i.b);
                if (reg > RSX_ROM_REG_LIMIT)
                    break;
                rsx_rom_set(i.a, bar_rd32(RSX_BAR0 + (u32)reg));
                break;
            }
            case ROM_STORE: {
                u64 v = rsx_rom_value(i.a);
                u64 reg = rsx_rom_value(i.b);
                if (reg > RSX_ROM_REG_LIMIT)
                    break;
                bar_wr32(RSX_BAR0 + (u32)reg, v);
                break;
            }
            case ROM_STORE_IMM: {
                u64 reg = rsx_rom_value(i.b);
                if (reg > RSX_ROM_REG_LIMIT)
                    break;
                bar_wr32(RSX_BAR0 + (u32)reg, rom_imm(i.a, i.c, i.d));
                break;
            }
            case ROM_ABORT:
                console_puts("rsx rom abort!\n");
            case ROM_END:
                goto done;
            case ROM_CALL: {
                int nd = depth + 1;
                rsx_rom_insn *script = g_rsx_rom_script;
                RSX_ASSERT(nd <= 15, 876);
                stack[depth] = pc;
                depth = nd;
                pc = &script[(u32)(i.a - 1)];
                break;
            }
            case ROM_RETURN:
                depth--;
                RSX_ASSERT(depth >= 0, 885);
                pc = stack[depth];
                break;
            case ROM_SELECT: {
                u64 cond = rsx_rom_value(i.b);
                u64 x = rsx_rom_value(i.c);
                u64 y = rsx_rom_value(i.d);
                rsx_rom_set(i.a, cond != 0 ? x : y);
                break;
            }
            case ROM_ADD:
                rsx_rom_set(i.a, rsx_rom_value(i.b) + rsx_rom_value(i.c));
                break;
            case ROM_SUB:
                rsx_rom_set(i.a, rsx_rom_value(i.b) - rsx_rom_value(i.c));
                break;
            case ROM_SHL:
                rsx_rom_set(i.a, rsx_rom_value(i.b) << rsx_rom_value(i.c));
                break;
            case ROM_SHL_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) << rom_imm(i.c, i.d, i.e));
                break;
            case ROM_SHR:
                rsx_rom_set(i.a, rsx_rom_value(i.b) >> rsx_rom_value(i.c));
                break;
            case ROM_SHR_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) >> rom_imm(i.c, i.d, i.e));
                break;
            case ROM_MUL:
                rsx_rom_set(i.a, rsx_rom_value(i.b) * rsx_rom_value(i.c));
                break;
            case ROM_DIV:
                rsx_rom_set(i.a, rsx_rom_value(i.b) / rsx_rom_value(i.c));
                break;
            case ROM_AND:
                rsx_rom_set(i.a, rsx_rom_value(i.b) & rsx_rom_value(i.c));
                break;
            case ROM_AND_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) & rom_imm(i.c, i.d, i.e));
                break;
            case ROM_OR:
                rsx_rom_set(i.a, rsx_rom_value(i.b) | rsx_rom_value(i.c));
                break;
            case ROM_OR_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) | rom_imm(i.c, i.d, i.e));
                break;
            case ROM_XOR:
                rsx_rom_set(i.a, rsx_rom_value(i.b) ^ rsx_rom_value(i.c));
                break;
            case ROM_JUMP:
                pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            case ROM_JEQ: {
                u64 x = rsx_rom_value(i.b);
                if ((u32)rsx_rom_value(i.c) == x)
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            }
            case ROM_JEQ_IMM:
                if (rom_imm(i.c, i.d, i.e) == rsx_rom_value(i.b))
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            case ROM_JNE: {
                u64 x = rsx_rom_value(i.b);
                if ((u32)rsx_rom_value(i.c) != x)
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            }
            case ROM_JNE_IMM:
                if (rom_imm(i.c, i.d, i.e) != rsx_rom_value(i.b))
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            case ROM_JLT: {
                u64 x = rsx_rom_value(i.b);
                if ((u32)rsx_rom_value(i.c) < x)
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            }
            case ROM_JLE: {
                u64 x = rsx_rom_value(i.b);
                if ((u32)rsx_rom_value(i.c) <= x)
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            }
            case ROM_JZ:
                if (rsx_rom_value(i.b) == 0)
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            case ROM_JNZ:
                if (rsx_rom_value(i.b) != 0)
                    pc = &g_rsx_rom_script[(u32)(i.a - 1)];
                break;
            case ROM_SEQ: {
                u64 x = rsx_rom_value(i.b);
                rsx_rom_set(i.a, x == (u32)rsx_rom_value(i.c));
                break;
            }
            case ROM_SEQ_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) == rom_imm(i.c, i.d, i.e));
                break;
            case ROM_SNE: {
                u64 x = rsx_rom_value(i.b);
                rsx_rom_set(i.a, x != (u32)rsx_rom_value(i.c));
                break;
            }
            case ROM_SNE_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) != rom_imm(i.c, i.d, i.e));
                break;
            case ROM_SGT: {
                u64 x = rsx_rom_value(i.b);
                rsx_rom_set(i.a, x > (u32)rsx_rom_value(i.c) ? 1 : 0);
                break;
            }
            case ROM_SGT_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) > rom_imm(i.c, i.d, i.e) ? 1 : 0);
                break;
            case ROM_SGE: {
                u64 x = rsx_rom_value(i.b);
                rsx_rom_set(i.a, x >= (u32)rsx_rom_value(i.c) ? 1 : 0);
                break;
            }
            case ROM_SGE_IMM:
                rsx_rom_set(i.a, rsx_rom_value(i.b) >= rom_imm(i.c, i.d, i.e) ? 1 : 0);
                break;
            case ROM_NOT:
                rsx_rom_set(i.a, rsx_rom_value(i.b) == 0);
                break;
            case ROM_BOOL:
                rsx_rom_set(i.a, rsx_rom_value(i.b) != 0);
                break;
            case ROM_DELAY:
                rsx_delay_usec(rom_imm(i.a, i.b, i.c));
                break;
            }
            pc++;
        }
    done:
        RSX_ASSERT((u64)g_rsx_rom != RSX_ROM_NONE, 1274);
        RSX_ASSERT((u64)g_rsx_rom_fields != RSX_ROM_NONE, 1275);
        for (u32 k = 0; k < 157; k++)
            bar_wr32(RSX_BAR0 + g_rsx_reg_init[k].m_offset, g_rsx_reg_init[k].m_value);
    } else {
        rsx28_post();
    }

    loader_param_table *params = loader_params();
    u64 memcheck = 0;
    loader_param_get(params, "sys.lv1.rsxmemcheck", &memcheck);
    if (memcheck != 0) {
        volatile u32 *fb = (volatile u32 *)(RSX_BAR0 + 0x80000000UL);
        u32 errors = 0;
        fb[0] = 0x55555555;
        for (u32 off = 0; off < 0x100000; off += 4)
            *(volatile u32 *)((char *)fb + (off & ~3U)) = off ^ 0x55555555;
        for (u32 off = 0; off < 0x100000; off += 4)
            errors += (*(volatile u32 *)((char *)fb + (off & ~3U)) ^ off ^ 0x55555555) != 0;
        if (errors != 0) {
            console_puts("rsx memory check failed. errors: ");
            put_long(errors);
            console_puts("\n");
        }
    }
    u64 debug = 0;
    loader_param_get(params, "sys.lv1.rsxdebug", &debug);
    u64 end = rsx_time_base();
    u64 clk = tb_clk();
    if (debug == 3) {
        console_puts("rsx t:    post ");
        g_console.set_base(10);
        put_long((end - start) * 10 / clk);
        console_puts(" us\n");
    }

    if (revision <= 2)
        rsx_read_chipid_rom();
    else
        rsx_read_chipid_fuses();
    g_rsx_rom_read = 1;
    g_rsx_rom_script = (rsx_rom_insn *)RSX_ROM_NONE;
    g_rsx_rom = (rsx_rom *)RSX_ROM_NONE;
    g_rsx_rom_fields = (rsx_rom_field *)RSX_ROM_NONE;
    g_rsx_rom_entries = (rsx_rom_entry *)RSX_ROM_NONE;
    g_rsx_rom_blocks = (char *)RSX_ROM_NONE;
}
