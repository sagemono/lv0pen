#include "hvcall.h"
#include "section.h"
#include "console.h"
#include "loader_param.h"
#include "hvcall_record.h"

typedef unsigned char u8;
typedef unsigned short u16;

struct be_node_info {
    char pad0[8];
    char *mmio;
    char pad10[0x14 - 0x10];
    u32 cpu;
};
be_node_info *sub_2BF324(unsigned int cpu);
unsigned int *sub_31CE5C(unsigned int spe);
int sub_31CE74();
class iic;
iic *cpu_iic(unsigned int cpu);
void iic_register(iic *c, int cls, void (*fn)(void *, void *, unsigned int), void *arg);

u8 g_spe_hang_report;
u8 g_spe_hang_reset = 1;
volatile int g_spe_hang_once;
u8 g_spe_hang_seen[6];
u64 g_spe_hang_mask;
u32 g_spe_hang_ids[6];
u32 g_spe_hang_select[6];
u32 g_spe_hang_match[4] = { 0xFF00FF00, 0xFF00FF00, 0xFF000000, 0xFF000000 };
u64 g_spe_hang_reports;

#define REG32(base, off)    (*(volatile u32 *)((base) + (off)))
#define REG64(base, off)    (*(volatile u64 *)((base) + (off)))

static inline void eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}

static inline u64 time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while ((u32)tb == 0);
    return tb;
}

u64 lv1_hcall_244(u64 flags)
{
    hvcall_gate gate;
    g_spe_hang_reset = (flags & 1) != 0;
    g_spe_hang_report = (flags >> 1) & 1;
    return 0;
}

void spe_hang_detected(void *, void *, unsigned int cpu);

static inline volatile u64 &spe_reg(char *spe, char *reg)
{
    return *(volatile u64 *)(spe + (u64)reg);
}

void spe_hang_init(long node)
{
    int old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(&g_spe_hang_once), "r"(0), "r"(1) : "cr0", "memory");
    switch (old) {
    case 0: {
        u64 dgbe = 6;
        loader_param_get(loader_params(), "sys.dbgcard.dgbe", &dgbe);
        g_spe_hang_report = 0;
        iic_register(cpu_iic(sub_2BF324(0)->cpu), 17, spe_hang_detected, 0);
        __asm__ volatile("lwsync" ::: "memory");
        g_spe_hang_once = 2;
        break;
    }
    case 1:
        __asm__ volatile("mr 1,1");
        while (g_spe_hang_once != 2)
            ;
        __asm__ volatile("mr 2,2");
        break;
    }
    char *base = sub_2BF324(node)->mmio;
    u64 bits = 0;
    __builtin_memset(g_spe_hang_seen, 0, sizeof g_spe_hang_seen);
    REG32(base, 0x509400) = 0;
    REG32(base, 0x509408) = 0;
    g_spe_hang_mask = 0;
    (void)REG32(base, 0x509400);
    int n = sub_31CE74();
    char *regs = base + 0x400000;
    for (int i = 0; i < n; i++) {
        u32 id = *sub_31CE5C(i);
        char *spe = (char *)((u64)id << 13);
        spe_reg(spe, regs + 0x3c8) = 0x2000000;
        spe_reg(spe, regs + 0x1070) = 0;
        spe_reg(spe, regs + 0x1050) = 0;
        spe_reg(spe, regs + 0x1058) = 0;
        spe_reg(spe, regs + 0x1060) = 0;
        spe_reg(spe, regs + 0x1068) = 0;
        spe_reg(spe, regs + 0x1048) = 0;
        if (i <= 5) {
            g_spe_hang_ids[i] = id;
            spe_reg(spe, regs + 0x1070) |= 0x8000;
            switch (i) {
            case 0:
                spe_reg(spe, regs + 0x1050) = 16;
                spe_reg(spe, regs + 0x3c8) |= 0x100000;
                break;
            case 1:
                spe_reg(spe, regs + 0x1058) = 16;
                spe_reg(spe, regs + 0x3c8) |= 0x80000;
                break;
            case 2:
                spe_reg(spe, regs + 0x1060) = 16;
                spe_reg(spe, regs + 0x3c8) |= 0x40000;
                break;
            case 3:
                spe_reg(spe, regs + 0x1068) = 16;
                spe_reg(spe, regs + 0x3c8) |= 0x20000;
                break;
            case 4:
                spe_reg(spe, regs + 0x1048) |= 0x1000;
                if (id & 1)
                    spe_reg(spe, regs + 0x3c8) |= 0x8800A000000UL;
                else
                    spe_reg(spe, regs + 0x3c8) |= 0x886000000UL;
                break;
            default:
                spe_reg(spe, regs + 0x1048) |= 16;
                if (id & 1)
                    spe_reg(spe, regs + 0x3c8) |= 0x88A000000UL;
                else
                    spe_reg(spe, regs + 0x3c8) |= 0x88006000000UL;
                break;
            }
        } else {
            g_spe_hang_mask |= 7UL << (id * 8);
            bits |= 1UL << (id * 8);
        }
    }
    REG64(base, 0x509878) = 0;
    REG64(base, 0x509868) = bits;
    REG64(base, 0x509860) = 0;
    REG64(base, 0x509848) = g_spe_hang_mask;
    REG64(base, 0x509438) = 0;
    REG32(base, 0x509410) = 0xFFFFFF00;
    g_spe_hang_select[0] = 0x13C00000;
    REG32(base, 0x509440) = 0x13C00000;
    g_spe_hang_select[1] = 0x17C00000;
    REG32(base, 0x509448) = 0x17C00000;
    g_spe_hang_select[2] = 0x1BC00000;
    REG32(base, 0x509450) = 0x1BC00000;
    g_spe_hang_select[3] = 0x1FC00000;
    REG32(base, 0x509458) = 0x1FC00000;
    g_spe_hang_select[4] = 0x11C00000;
    REG32(base, 0x509460) = 0x11C00000;
    g_spe_hang_select[5] = 0x91C00000;
    REG32(base, 0x509468) = 0x91C00000;
    REG32(base, 0x509418) = 0xFF00FF00;
    REG32(base, 0x509420) = 0xFF00FF00;
    REG32(base, 0x509428) = 0xFF000000;
    REG32(base, 0x509430) = 0xFF000000;
    REG32(base, 0x509400) = 0xFC000000;
    REG32(base, 0x5090a8) = 0x44005500;
    REG32(base, 0x509008) = 0x20000000;
    REG32(base, 0x509408) = 0xF1E00000;
}

void spe_hang_stop(long node)
{
    char *base = sub_2BF324(node)->mmio;
    REG32(base, 0x509400) = 0;
    REG32(base, 0x509408) = 0;
    (void)REG32(base, 0x509400);
    int n = sub_31CE74();
    char *regs = base + 0x400000;
    for (int i = 0; i < n; i++) {
        char *spe = (char *)((u64)*sub_31CE5C(i) << 13);
        spe_reg(spe, regs + 0x3c8) = 0x2000000;
        spe_reg(spe, regs + 0x1070) = 0;
        spe_reg(spe, regs + 0x1050) = 0;
        spe_reg(spe, regs + 0x1058) = 0;
        spe_reg(spe, regs + 0x1060) = 0;
        spe_reg(spe, regs + 0x1068) = 0;
        spe_reg(spe, regs + 0x1048) = 0;
    }
    __builtin_memset(g_spe_hang_seen, 0, sizeof g_spe_hang_seen);
}

static int find_guid(char *ls, u64 npc, u16 *guid)
{
    int expect = 4;
    for (u32 *p = (u32 *)(ls + npc); (char *)p >= ls; p--) {
        u32 w = *p;
        int idx = (w >> 7) & 3;
        if ((w & 0xFE00007F) == 0x42000002 && idx == expect - 1) {
            expect = idx;
            guid[idx] = w >> 9;
            if (idx == 0)
                break;
        } else
            expect = 4;
    }
    return expect;
}

void spe_hang_detected(void *, void *, unsigned int cpu)
{
    char *base = sub_2BF324(cpu)->mmio;
    REG32(base, 0x509408) = 0x71E00000;
    eieio();
    u32 status = REG32(base, 0x509400);
    u64 hung[6] = { 0, 0, 0, 0, 0, 0 };
    for (int i = 0; i != 6; i++) {
        u32 *match = i > 3 ? &g_spe_hang_match[i - 4] : &g_spe_hang_match[i];
        if ((status & (1 << (31 - i))) == 0) {
            if (g_spe_hang_seen[i] == 1)
                hung[i] = 1;
            continue;
        }
        if (g_spe_hang_seen[i] != 0) {
            u32 s = g_spe_hang_select[i] | 0x01000000;
            g_spe_hang_select[i] = s;
            REG32(base, 0x509440 + 8 * i) = s;
            if (i > 3)
                *match = (*match & 0xFFFF0000) | 0xFF00;
            else
                *match = (*match & 0xFFFF) | 0xFF000000;
            g_spe_hang_seen[i] = 0;
            continue;
        }
        hung[i] = 1;
        char *spe = base + ((u64)g_spe_hang_ids[i] << 19);
        if ((REG32(spe, 0x44024) & 1) == 0) {
            u32 s = g_spe_hang_select[i] & ~0x01000000;
            g_spe_hang_select[i] = s;
            REG32(base, 0x509440 + 8 * i) = s;
            if (i > 3)
                *match = (*match & 0xFFFF0000) | 0xFFFE;
            else
                *match = (*match & 0xFFFF) | 0xFFFE0000;
            g_spe_hang_seen[i] = 1;
            continue;
        }
        if (!g_spe_hang_report || g_spe_hang_reports > 4)
            continue;
        g_spe_hang_reports++;
        u32 run = REG32(spe, 0x4401c);
        REG32(spe, 0x4401c) = 0;
        eieio();
        u64 npc = REG32(spe, 0x44034) & 0x3FFFC;
        u16 guid[4] = { 0, 0, 0, 0 };
        int missing = find_guid(spe, npc, guid);
        eieio();
        REG32(spe, 0x4401c) = run;
        console_puts("SPE hang is detected: GUID ");
        if (missing != 0)
            console_puts("UNKNOWN");
        else
            for (int k = 0; k != 4; k++)
                put_number(guid[k], 16, 4);
        console_puts(", NPC ");
        put_number(npc, 16, 8);
        console_puts("\n");
    }
    REG32(base, 0x509410) = 0xFFFFFF00;
    REG32(base, 0x509418) = g_spe_hang_match[0];
    REG32(base, 0x509420) = g_spe_hang_match[1];
    REG32(base, 0x509428) = g_spe_hang_match[2];
    REG32(base, 0x509430) = g_spe_hang_match[3];
    REG32(base, 0x509408) = 0xF1E00000;
    eieio();
    if (!g_spe_hang_reset)
        return;
    u64 mask = g_spe_hang_mask;
    for (int i = 0; i != 6; i++)
        if (hung[i] != 0)
            mask |= 4UL << (8 * (u8)g_spe_hang_ids[i]);
    REG64(base, 0x509848) = mask;
    (void)REG64(base, 0x509848);
    u64 end = time_base() * 8 + 26;
    while (end > time_base())
        ;
    REG64(base, 0x509848) = g_spe_hang_mask;
    end = time_base() + 26;
    while (end > time_base())
        ;
}

HVCALL_RECORD(g_hvcall_244, 244, lv1_hcall_244);
