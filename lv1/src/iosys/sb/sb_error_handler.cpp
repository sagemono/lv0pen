#include "iosys_ioif.h"
#include "io_irq.h"
#include "console.h"

class sb_irq_callback {
public:
    virtual ~sb_irq_callback();
    char pad8[0x18 - 0x08];
    int m_irq;
    io_irq_table *m_table;
};

class sb_error_handler {
public:
    ioif *m_io;
    sb_irq_callback *m_irq0;
    sb_irq_callback *m_irq1;
    sb_irq_callback *m_irq2;
    sb_irq_callback *m_irq3;
    sb_irq_callback *m_irq4;
    sb_irq_callback *m_irq5;
    int m_level;
    bool m_started;
    u64 m_sources;
    bool m_trace;
    bool m_trace_done;

    sb_error_handler(ioif *io, int level);
    virtual ~sb_error_handler();

    volatile u32 &reg(u64 off)
    {
        return *(volatile u32 *)((m_io->m_sb_base + off) | 0x8000000000000000UL);
    }

    void add_source(int bit);
    void dump_ioif_trace();
    void check_usb1();
    void check_usb0();
    void check_gbec();
    void dump_ioifc();
    void dump_root_error();
    void dump_access_error();
    void dump_protection_error();
    void check_pciex();
    void check_ebusc();
    void check_gbusc();
    void mask_pciex();
    void unmask_pciex();
    void check_pci();
    void check_atac1();
    void check_atac0();
    void handle_ioif_event();
    void enable_source(u64 src);
    void disable_source(u64 src);
    void check_epcic();
    int start();
    int stop();
    void release();

    static int pciexc_serr();
    static void check_all();
    static int sberr(long x);
    static void check_source(u64 src);
    static int pciexc_internal();
    static void clear_source(u64 src);
    static int epcic_serr();
    static int epcic_internal();
};

sb_error_handler *g_sb_error_handler;

#define put_hex(v) (g_console.set_base(16), put_long(v))

sb_error_handler::sb_error_handler(ioif *io, int level)
{
    m_io = io;
    g_sb_error_handler = this;
    m_level = level;
    m_irq0 = 0;
    m_irq1 = 0;
    m_irq2 = 0;
    m_irq3 = 0;
    m_irq4 = 0;
    m_irq5 = 0;
    m_started = false;
    m_sources = 0;
    m_trace = false;
    m_trace_done = false;
    if (level > 3)
        m_level = 3;
}

void sb_error_handler::add_source(int bit)
{
    m_sources |= 1UL << bit;
}

void sb_error_handler::dump_ioif_trace()
{
    for (int i = 300; i != 0; i--)
        (void)(u32)reg(0x80808);
    reg(0x80800) = 1;
    u32 status = reg(0x80300);
    char *base = (char *)get_ioif()->m_sb_base;
    if (status & 1) {
        if (m_trace_done) {
            console_puts("IOIF trace completed.\n");
        } else {
            console_puts(" ioifc event status       : 0x");
            put_hex(status);
            console_puts("\n");
            console_puts("# checkstop 0x");
            put_hex(0x80314);
            console_puts("  0x");
            put_hex(reg(0x80314));
            console_puts("\n");
            console_puts("=== Begin of TRACE DUMP ===\n");
            for (volatile u32 *row = (volatile u32 *)(base + 0x82000);
                 row != (volatile u32 *)(base + 0x84000); row += 16) {
                volatile u32 *w = row;
                for (int i = 0; i < 16; i++, w++) {
                    for (int shift = 28; ; shift -= 4) {
                        u32 d = (*w >> shift) & 15;
                        put_char(d <= 9 ? d + '0' : d + 'A' - 10);
                        if (shift == 0)
                            break;
                    }
                    console_puts(" ");
                }
                console_puts("\n");
            }
            console_puts("=== End of TRACE DUMP ===\n");
        }
    } else if (m_trace) {
        console_puts("TRACE DUMP FAILED\n");
    }
    m_trace = false;
    reg(0x802E8) = 0;
}

void sb_error_handler::check_usb1()
{
    u32 e = reg(0x3820800);
    if (e & 0x10000000) {
        console_puts("### EHCI1 error interrupt: 0x");
        put_hex(e);
        console_puts("\n");
        console_puts("###  Response Error\n");
        console_puts("\n");
    }
    int o = reg(0x3020800);
    if (o & 0xB0000000) {
        console_puts("### OHCI1 error interrupt: 0x");
        put_hex((u32)o);
        console_puts("\n");
        if (o & 0x20000000) {
            console_puts("###  Protection Error\n");
            console_puts("###   Error address: 0x");
            put_hex(reg(0x3020F50));
            console_puts("\n");
            console_puts("###   Error command: 0x");
            put_hex(reg(0x3020F54));
            console_puts("\n\n");
        }
        if (o & 0x10000000) {
            console_puts("###  Response Error\n");
            console_puts("\n");
        }
        if (o < 0) {
            console_puts("###  SError\n");
            console_puts("\n");
        }
    }
}

void sb_error_handler::check_usb0()
{
    u32 e = reg(0x3810800);
    if (e & 0x10000000) {
        console_puts("### EHCI0 error interrupt: 0x");
        put_hex(e);
        console_puts("\n");
        console_puts("###  Response Error\n");
        console_puts("\n");
    }
    int o = reg(0x3010800);
    if (o & 0xB0000000) {
        console_puts("### OHCI0 error interrupt: 0x");
        put_hex((u32)o);
        console_puts("\n");
        if (o & 0x20000000) {
            console_puts("###  Protection Error\n");
            console_puts("###   Error address: 0x");
            put_hex(reg(0x3010F50));
            console_puts("\n");
            console_puts("###   Error command: 0x");
            put_hex(reg(0x3010F54));
            console_puts("\n\n");
        }
        if (o & 0x10000000) {
            console_puts("###  Response Error\n");
            console_puts("\n");
        }
        if (o < 0) {
            console_puts("###  SError\n");
            console_puts("\n");
        }
    }
}

void sb_error_handler::check_gbec()
{
    u32 s = reg(0x3004000);
    if (!(s & 0x60))
        return;
    console_puts("### GBEC error interrupt(summary): 0x");
    put_hex(s);
    console_puts("\n");
    if (!(s & 0x7FF0000))
        return;
    u32 e = reg(0x3004004);
    console_puts("### GBEC error interrupt1: 0x");
    put_hex(e);
    console_puts("\n");
    if (e & 0x7800000) {
        console_puts("###  Rx Protection Error\n");
        console_puts("###   Error address: 0x");
        put_hex(reg(0x3004F50));
        console_puts("\n");
        console_puts("###   Error command: 0x");
        put_hex(reg(0x3004F54));
        console_puts("\n\n");
    }
    if (e & 0x400000) {
        console_puts("###  Tx Protection Error\n");
        console_puts("###   Error address: 0x");
        put_hex(reg(0x3004F58));
        console_puts("\n");
        console_puts("###   Error command: 0x");
        put_hex(reg(0x3004F5C));
        console_puts("\n\n");
    }
    if (e & 0x1E0000) {
        console_puts("###  Rx Response Error\n");
        console_puts("\n");
    }
    if (e & 0x10000) {
        console_puts("###  Tx Response Error\n");
        console_puts("\n");
    }
}

void sb_error_handler::dump_ioifc()
{
    console_puts("Dump ioifc error info\n");
    u32 s = reg(0x80300);
    if (s == 0) {
        console_puts(" ioifc event status       : 0x");
        put_hex(0);
        console_puts(" : NO ERROR\n");
        return;
    }
    console_puts(" ioifc event status       : 0x");
    put_hex(s);
    console_puts("\n");
    console_puts(" interrupt mask           : 0x");
    put_hex(reg(0x80304));
    console_puts("\n");
    console_puts(" IOIFC BUS ERROR LOG      : 0x");
    put_hex(reg(0x10B0));
    console_puts("\n");
    console_puts(" IOIFC BUS ERROR LOG ADDR : 0x");
    put_hex(reg(0x10A8));
    console_puts("\n");
    console_puts(" debug mem trigger enable : 0x");
    put_hex(reg(0x8030C));
    console_puts("\n");
    console_puts(" check stop output enable : 0x");
    put_hex(reg(0x80310));
    console_puts("\n");
    console_puts(" check stop status        : 0x");
    put_hex(reg(0x80314));
    console_puts("\n");
    console_puts(" signal polar reverse     : 0x");
    put_hex(reg(0x80318));
    console_puts("\n");
}

#define PCIEX_CFG_READ(idx) \
    ({ char *b_ = (char *)m_io->m_sb_base + 0x10000; reg(0xE000) = (idx); \
       __asm__ volatile("eieio"); \
       *(volatile u32 *)((u64)(b_ - 8184) | 0x8000000000000000UL); })

void sb_error_handler::dump_root_error()
{
    if (!m_io->is_chip_type1())
        return;
    u32 v = PCIEX_CFG_READ(0xFA0130);
    console_puts("# root error : 0x");
    put_hex(v);
    console_puts("\n");
    console_puts("  root error id : 0x");
    put_hex(PCIEX_CFG_READ(0xFA0134));
    console_puts("\n");
    v = PCIEX_CFG_READ(0xFA0048);
    console_puts("  device status : 0x");
    put_hex(v);
    console_puts("\n");
    v = PCIEX_CFG_READ(0xFA0110);
    console_puts("  correctable error : 0x");
    put_hex(v);
    console_puts("\n");
    v = PCIEX_CFG_READ(0xFA0104);
    console_puts("  uncorrectable error : 0x");
    put_hex(v);
    console_puts("\n");
    console_puts("  first error ptr : 0x");
    put_hex(PCIEX_CFG_READ(0xFA0118));
    console_puts("\n");
    console_puts("  header[0] log : 0x");
    put_hex(PCIEX_CFG_READ(0xFA011C));
    console_puts("\n");
    console_puts("  header[1] log : 0x");
    put_hex(PCIEX_CFG_READ(0xFA0120));
    console_puts("\n");
    console_puts("  header[2] log : 0x");
    put_hex(PCIEX_CFG_READ(0xFA0124));
    console_puts("\n");
    console_puts("  header[3] log : 0x");
    put_hex(PCIEX_CFG_READ(0xFA0128));
    console_puts("\n");
}

void sb_error_handler::dump_access_error()
{
    if (!m_io->is_chip_type1())
        return;
    u32 v = reg(0xE034);
    console_puts("# core & device access error : 0x");
    put_hex(v);
    console_puts("\n");
    if (v & 0x3000000)
        console_puts("  dummy access error\n");
    if (v & 0xFF0000)
        console_puts("  common access error\n");
    if (!(v & 0x1FF))
        return;
    console_puts("  portA access error\n");
    if (v & 0x60) {
        console_puts("   completion status error\n");
        u32 s = reg(0xE060);
        console_puts("    status:0x");
        put_hex(s >> 16);
        console_puts("    completorID:0x");
        put_long((u16)s);
        console_puts("\n");
    }
    if (v & 0x18) {
        console_puts("   completion length error\n");
        u32 s = reg(0xE068);
        console_puts("    completorID:0x");
        put_long((u16)s);
        console_puts("\n");
    }
}

void sb_error_handler::dump_protection_error()
{
    if (!m_io->is_chip_type1())
        return;
    u32 v = reg(0xE044);
    console_puts("# protection error : 0x");
    put_hex(v);
    if (v & 0x10000)
        console_puts("  siliconback bus plane serror\n");
    if (v & 1) {
        console_puts("  Thread0 error. addr:0x");
        put_hex(reg(0xEF50));
        console_puts(" cmd:0x");
        put_hex(reg(0xEF54));
        console_puts("\n");
        console_puts("  RequesterID : 0x");
        put_hex(reg(0xE048) >> 16);
        console_puts("\n");
    }
    if (v & 2) {
        console_puts("  Thread1 error. addr:0x");
        put_hex(reg(0xEF58));
        console_puts(" cmd:0x");
        put_hex(reg(0xEF5C));
        console_puts("\n");
        console_puts("  RequesterID : 0x");
        put_hex((u16)reg(0xE048));
        console_puts("\n");
    }
    if (v & 4) {
        console_puts("  Thread2 error. addr:0x");
        put_hex(reg(0xEF60));
        console_puts(" cmd:0x");
        put_hex(reg(0xEF64));
        console_puts("\n");
        console_puts("  RequesterID : 0x");
        put_hex(reg(0xE04C) >> 16);
        console_puts("\n");
    }
    if (v & 8) {
        console_puts("  Thread3 error. addr:0x");
        put_hex(reg(0xEF68));
        console_puts("cmd:0x");
        put_hex(reg(0xEF6C));
        console_puts("\n");
        console_puts("  RequesterID : 0x");
        put_hex((u16)reg(0xE04C));
        console_puts("\n");
    }
}

void sb_error_handler::check_pciex()
{
    if (!m_io->is_chip_type1())
        return;
    char *b = (char *)m_io->m_sb_base + 0x10000;
    u64 real = 0x8000000000000000UL;
    if (*(volatile u32 *)((u64)(b - 0x1010) | real) != 0x70100)
        return;
    u32 v = *(volatile u32 *)((u64)(b - 0x1FD4) | real);
    if (!(v & 0xE001))
        return;
    console_puts("### PCI Ex error interrupt: 0x");
    put_hex(v);
    console_puts("\n");
    if (v & 0x100000) {
        console_puts("###  SbError\n");
        console_puts("\n");
    }
    if (v & 0x4000)
        dump_protection_error();
    if (v & 0x2000)
        dump_access_error();
    if (v & 1)
        dump_root_error();
}

void sb_error_handler::check_ebusc()
{
    if (m_io->is_chip_type1())
        return;
    int v = reg(0xFFF000);
    if (!(v & 0xE0070000))
        return;
    console_puts("### EBUSC error interrupt: 0x");
    put_hex((u32)v);
    console_puts("\n");
    if (v & 0x20000000) {
        console_puts("###  Protection Error\n");
        console_puts("###   Error address: 0x");
        put_hex(reg(0xFFFF50));
        console_puts("\n");
        console_puts("###   Error command: 0x");
        put_hex(reg(0xFFFF54));
        console_puts("\n\n");
    }
    if (v < 0) {
        console_puts("###  SError\n");
        console_puts("\n");
    }
    if (v & 0x40000000) {
        console_puts("###  Response error\n");
        console_puts("\n");
    }
    if (v & 0x40000) {
        console_puts("###  Address Hole Write error\n");
        console_puts("\n");
    }
    if (v & 0x20000) {
        console_puts("###  Master transaction flow timeout error\n");
        console_puts("\n");
    }
    if (v & 0x10000) {
        console_puts("###  Slave transaction flow timeout error\n");
        console_puts("\n");
    }
}

void sb_error_handler::check_gbusc()
{
    if (!m_io->is_chip_type1())
        return;
    int v = reg(0x1C28);
    if (!(v & 0x8038003F))
        return;
    console_puts("### GBUSC error interrupt: 0x");
    put_hex((u32)v);
    console_puts("\n");
    if (v & 0x3F) {
        console_puts("###  Protection Error\n");
        console_puts("###   Error address0: 0x");
        put_hex(reg(0x1C90));
        console_puts("\n");
        console_puts("###   Error address1: 0x");
        put_hex(reg(0x1C94));
        console_puts("\n");
        console_puts("###   Error address2: 0x");
        put_hex(reg(0x1C98));
        console_puts("\n");
        console_puts("###   Error address3: 0x");
        put_hex(reg(0x1C9C));
        console_puts("\n");
        console_puts("###   Error address4: 0x");
        put_hex(reg(0x1CA0));
        console_puts("\n");
        console_puts("###   Error address5: 0x");
        put_hex(reg(0x1CA4));
        console_puts("\n\n");
    }
    if (v < 0) {
        console_puts("###  SError\n");
        console_puts("\n");
    }
    if (v & 0x200000) {
        console_puts("###  OCP->GBUS timeout error\n");
        console_puts("\n");
    }
    if (v & 0x100000) {
        console_puts("###  GBUS timeout error\n");
        console_puts("\n");
    }
    if (v & 0x80000) {
        console_puts("###  GBUS master read access error\n");
        console_puts("\n");
    }
}

void sb_error_handler::mask_pciex()
{
    if (!m_io->is_chip_type1())
        return;
    char *b = (char *)m_io->m_sb_base + 0x10000;
    volatile u32 *e040 = &reg(0xE040);
    volatile u32 *e030 = &reg(0xE030);
    volatile u32 *index = &reg(0xE000);
    if (reg(0xEFF0) != 0x70100)
        return;
    volatile u32 *e028 = &reg(0xE028);
    *e028 &= 0xFFFF1FFE;
    *e040 &= 0xFFFEFFF0;
    *e030 &= 0xFC00FE00;
    *index = 0xFA0108;
    __asm__ volatile("eieio");
    volatile u32 *rdata = (volatile u32 *)((u64)(b - 8184) | 0x8000000000000000UL);
    u32 v = *rdata & 0xFFE00FEE;
    *index = 0xFB0108;
    __asm__ volatile("eieio");
    volatile u32 *wdata = (volatile u32 *)((u64)(b - 8188) | 0x8000000000000000UL);
    *wdata = v;
    *index = 0xFA0114;
    __asm__ volatile("eieio");
    v = *rdata & 0xFFFFEE3E;
    *index = 0xFB0114;
    __asm__ volatile("eieio");
    *wdata = v;
    *index = 0xFA012C;
    __asm__ volatile("eieio");
    v = *rdata & ~7;
    *index = 0xFB012C;
    __asm__ volatile("eieio");
    *wdata = v;
}

void sb_error_handler::unmask_pciex()
{
    if (!m_io->is_chip_type1())
        return;
    char *b = (char *)m_io->m_sb_base + 0x10000;
    volatile u32 *e040 = &reg(0xE040);
    volatile u32 *e028 = &reg(0xE028);
    volatile u32 *eff0 = &reg(0xEFF0);
    volatile u32 *e030 = &reg(0xE030);
    volatile u32 *index = &reg(0xE000);
    if (*eff0 != 0x70100)
        return;
    *e028 |= 0xE001;
    *e040 |= 0x1000F;
    *e030 |= 0x3FF01FF;
    *index = 0xFA0108;
    __asm__ volatile("eieio");
    volatile u32 *rdata = (volatile u32 *)((u64)(b - 8184) | 0x8000000000000000UL);
    u32 v = *rdata | 0x1FF011;
    *index = 0xFB0108;
    __asm__ volatile("eieio");
    volatile u32 *wdata = (volatile u32 *)((u64)(b - 8188) | 0x8000000000000000UL);
    *wdata = v;
    *index = 0xFA0114;
    __asm__ volatile("eieio");
    v = *rdata | 0x11C1;
    *index = 0xFB0114;
    __asm__ volatile("eieio");
    *wdata = v;
    *index = 0xFA012C;
    __asm__ volatile("eieio");
    v = *rdata | 7;
    *index = 0xFB012C;
    __asm__ volatile("eieio");
    *wdata = v;
}

void sb_error_handler::check_pci()
{
    if (m_io->is_chip_type4())
        return;
    u32 v = reg(0xD118);
    if (v & 0xF) {
        console_puts("### PCI Master error or Reset assert ");
        put_hex(v);
        console_puts("\n");
        if (v & 8) {
            console_puts("### PCI Master parity error addr(PCI): 0x");
            put_hex(reg(0xD164));
            console_puts("\n");
        }
        if (v & 4) {
            console_puts("### PCI Master fatal error addr(PCI): 0x");
            put_hex(reg(0xD164));
            console_puts("\n");
        }
        if (v & 2)
            console_puts("### PCI Reset asserted\n");
        if (v & 1)
            console_puts("### PCI Reset deasserted\n");
    }
    u32 e = reg(0xD808);
    if (!(e & 0x3F0000))
        return;
    console_puts("### PCI error interrupt: 0x");
    put_hex(e);
    console_puts("\n");
    if (e & 0x200000) {
        console_puts("###  Response Error\n");
        console_puts("\n");
    }
    if (e & 0x100000) {
        console_puts("###  SbError\n");
        console_puts("\n");
    }
    if (e & 0x80000) {
        console_puts("###  Protection Error\n");
        console_puts("###   Error address: 0x");
        put_hex(reg(0xDF50));
        console_puts("\n");
        console_puts("###   Error command: 0x");
        put_hex(reg(0xDF54));
        console_puts("\n\n");
    }
    if (e & 0x20000) {
        console_puts("###  PCI PERR\n");
        console_puts("\n");
    }
    if (e & 0x40000) {
        console_puts("###  PCI SERR\n");
        console_puts("\n");
    }
    if (e & 0x10000) {
        console_puts("###  PCI Controller error\n");
        console_puts("\n");
    }
}

void sb_error_handler::check_atac1()
{
    if (m_io->is_chip_type3() || m_io->is_chip_type4())
        return;
    int v = reg(0x3801014);
    if (!(v & 0xD1000000))
        return;
    console_puts("### ATAC1 error interrupt: 0x");
    put_hex((u32)v);
    console_puts("\n");
    if (v & 0x40000000) {
        console_puts("###  Protection Error\n");
        console_puts("###   Error address: 0x");
        put_hex(reg(0x3001F50));
        console_puts("\n");
        console_puts("###   Error command: 0x");
        put_hex(reg(0x3001F54));
        console_puts("\n\n");
    }
    if (v & 0x10000000) {
        console_puts("###  Response Error\n");
        console_puts("\n");
    }
    if (v < 0) {
        console_puts("###  SError\n");
        console_puts("\n");
    }
    if (v & 0x1000000) {
        console_puts("###  Illegal configuration error\n");
        console_puts("\n");
    }
}

void sb_error_handler::check_atac0()
{
    if (m_io->is_chip_type3() || m_io->is_chip_type4())
        return;
    int v = reg(0x3800014);
    if (!(v & 0xD1000000))
        return;
    console_puts("### ATAC0 error interrupt: 0x");
    put_hex((u32)v);
    console_puts("\n");
    if (v & 0x40000000) {
        console_puts("###  Protection Error\n");
        console_puts("###   Error address: 0x");
        put_hex(reg(0x3000F50));
        console_puts("\n");
        console_puts("###   Error command: 0x");
        put_hex(reg(0x3000F54));
        console_puts("\n\n");
    }
    if (v & 0x10000000) {
        console_puts("###  Response Error\n");
        console_puts("\n");
    }
    if (v < 0) {
        console_puts("###  SError\n");
        console_puts("\n");
    }
    if (v & 0x1000000) {
        console_puts("###  Illegal configuration error\n");
        console_puts("\n");
    }
}

int sb_error_handler::pciexc_serr()
{
    console_puts("[EH] pciexc_serr\n");
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_pciex();
    return 0;
}

void sb_error_handler::check_all()
{
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_gbec();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_atac0();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_atac1();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_usb0();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_usb1();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_gbusc();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_ebusc();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_pci();
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_pciex();
}

void sb_error_handler::handle_ioif_event()
{
    char *base = (char *)m_io->m_sb_base;
    u32 event = *(volatile u32 *)((u64)(base + 0x80300) | 0x8000000000000000UL);
    u32 log = *(volatile u32 *)((u64)(base + 0x10B0) | 0x8000000000000000UL);
    u32 addr = *(volatile u32 *)((u64)(base + 0x10A8) | 0x8000000000000000UL);
    if (event == 0)
        return;
    if (log != 0 || m_level > 1) {
        console_puts("[EH] ioif event:0x");
        put_hex(event);
        console_puts(" log:0x");
        put_hex(log);
        console_puts(" sb address:0x");
        put_hex(addr);
        console_puts("\n");
    }
    if (m_level == 2) {
        dump_ioifc();
        check_usb0();
        check_usb1();
    } else if (m_level == 3) {
        dump_ioifc();
        check_all();
    }
    if (m_trace)
        dump_ioif_trace();
    reg(0x80300) = event;
    reg(0x10B0) = log & 0x80000000;
    if (((log >> 24) & 0xF) == 0)
        return;
    if ((event & 0x8000) && addr - 0x3010000 > 0xFFFF && addr - 0x3810000 > 0xFFFF
        && addr - 0x3020000 > 0xFFFF && addr - 0x3820000 > 0xFFFF) {
        console_puts("[EH] Fatal error\n");
        check_all();
        abort();
    }
}

int sb_error_handler::sberr(long x)
{
    if (x == 0)
        console_puts("[EH] SBERR happened!\n");
    g_sb_error_handler->handle_ioif_event();
    return 0;
}

void sb_error_handler::check_source(u64 src)
{
    switch (src) {
    case 8:
        if (g_sb_error_handler != 0)
            g_sb_error_handler->check_gbec();
        break;
    case 10:
    case 16:
        if (g_sb_error_handler != 0)
            g_sb_error_handler->check_usb0();
        break;
    case 11:
    case 17:
        if (g_sb_error_handler != 0)
            g_sb_error_handler->check_usb1();
        break;
    case 12:
        if (g_sb_error_handler != 0)
            g_sb_error_handler->check_atac0();
        break;
    case 13:
        if (g_sb_error_handler != 0)
            g_sb_error_handler->check_atac1();
        break;
    case 41:
        if (g_sb_error_handler != 0) {
            g_sb_error_handler->check_gbusc();
            if (g_sb_error_handler != 0)
                g_sb_error_handler->check_ebusc();
        }
        break;
    }
}

int sb_error_handler::pciexc_internal()
{
    console_puts("[EH] pciexc_internal\n");
    if (g_sb_error_handler != 0)
        g_sb_error_handler->check_pciex();
    return 0;
}

void sb_error_handler::enable_source(u64 src)
{
    switch (src) {
    case 8:
        reg(0x3004010) |= 0x60;
        reg(0x3004014) |= 0x7FF0000;
        reg(0x3004018) = reg(0x3004018);
        break;
    case 10:
    case 16:
        reg(0x3010804) |= 0xB0000000;
        reg(0x3810804) |= 0x10000000;
        break;
    case 11:
    case 17:
        reg(0x3020804) |= 0xB0000000;
        reg(0x3820804) |= 0x10000000;
        break;
    case 41:
        if (m_io->is_chip_type1()) {
            reg(0x1C20) |= 0x8038003F;
            reg(0x1C24) |= 0x8038003F;
        }
        if (!m_io->is_chip_type1())
            reg(0xFFF004) |= 0xE0070000;
        break;
    }
}

void sb_error_handler::disable_source(u64 src)
{
    switch (src) {
    case 8:
        reg(0x3004010) &= ~0x60;
        reg(0x3004014) &= ~0x7FF0000;
        reg(0x3004018) = reg(0x3004018);
        break;
    case 10:
    case 16:
        reg(0x3010804) &= 0x4FFFFFFF;
        reg(0x3810804) &= ~0x10000000;
        break;
    case 11:
    case 17:
        reg(0x3020804) &= 0x4FFFFFFF;
        reg(0x3820804) &= ~0x10000000;
        break;
    case 12:
        if (!m_io->is_chip_type3() && !m_io->is_chip_type4())
            reg(0x3800010) &= 0x2EFFFFFF;
        break;
    case 13:
        if (!m_io->is_chip_type3() && !m_io->is_chip_type4())
            reg(0x3801010) &= 0x2EFFFFFF;
        break;
    case 41:
        if (m_io->is_chip_type1()) {
            reg(0x1C20) &= 0x7FC7FFC0;
            reg(0x1C24) &= 0x7FC7FFC0;
        }
        if (!m_io->is_chip_type1())
            reg(0xFFF004) &= 0x1FF8FFFF;
        break;
    }
}

void sb_error_handler::clear_source(u64 src)
{
    switch (src) {
    case 8: {
        sb_error_handler *h = g_sb_error_handler;
        u32 v = h->reg(0x3004000);
        if ((v & 0x60) && (v & 0x7FF0000))
            h->reg(0x3004004) = h->reg(0x3004004);
        break;
    }
    case 10:
    case 16: {
        sb_error_handler *h = g_sb_error_handler;
        if (h->reg(0x3810800) & 0x10000000)
            h->reg(0x3810800) = 0x10000000;
        if (h->reg(0x3010800) & 0xB0000000)
            h->reg(0x3010800) = 0xB0000000;
        break;
    }
    case 11:
    case 17: {
        sb_error_handler *h = g_sb_error_handler;
        if (h->reg(0x3820800) & 0x10000000)
            h->reg(0x3820800) = 0x10000000;
        if (h->reg(0x3020800) & 0xB0000000)
            h->reg(0x3020800) = 0xB0000000;
        break;
    }
    case 12: {
        sb_error_handler *h = g_sb_error_handler;
        if (h->m_io->is_chip_type3() || h->m_io->is_chip_type4())
            break;
        if (h->reg(0x3800014) & 0xD1000000)
            h->reg(0x3800014) = 0xD1000000;
        break;
    }
    case 13: {
        sb_error_handler *h = g_sb_error_handler;
        if (h->m_io->is_chip_type3() || h->m_io->is_chip_type4())
            break;
        if (h->reg(0x3801014) & 0xD1000000)
            h->reg(0x3801014) = 0xD1000000;
        break;
    }
    case 41: {
        sb_error_handler *h = g_sb_error_handler;
        if (h->m_io->is_chip_type1() && (h->reg(0x1C28) & 0x8038003F))
            h->reg(0x1C28) = 0x8038003F;
        h = g_sb_error_handler;
        if (!h->m_io->is_chip_type1() && (h->reg(0xFFF000) & 0xE0070000))
            h->reg(0xFFF000) = 0xE0070000;
        break;
    }
    }
}

void sb_error_handler::check_epcic()
{
    if (m_io->is_chip_type4())
        return;
    (void)(u32)reg(0xD118);
    u32 v = reg(0xD808);
    if ((v & 0x3F0000) && (v & 0x80000) && !m_io->is_chip_type4()) {
        volatile u32 *status = &reg(0xD808);
        volatile u32 *log0 = &reg(0xDF50);
        volatile u32 *log1 = &reg(0xDF54);
        volatile u32 *addr = &reg(0xD818);
        for (int i = 1000; i != 0; i--) {
            if (!(*status & 0x80000))
                break;
            *status = 0x80000;
            (void)*log0;
            (void)*log1;
            *addr = 0;
            if (*status & 0x80000)
                continue;
            if (!(*status & 0x80000))
                break;
        }
    }
    char *b = (char *)m_io->m_sb_base + 0x10000;
    *(volatile u32 *)((u64)(b - 12008) | 0x8000000000000000UL) =
        *(volatile u32 *)((u64)(b - 12008) | 0x8000000000000000UL);
    *(volatile u32 *)((u64)(b - 10232) | 0x8000000000000000UL) =
        *(volatile u32 *)((u64)(b - 10232) | 0x8000000000000000UL);
    check_pci();
}

int sb_error_handler::epcic_serr()
{
    g_sb_error_handler->check_epcic();
    console_puts("[EH] epcic_serr\n");
    return 0;
}

int sb_error_handler::epcic_internal()
{
    if (g_sb_error_handler != 0) {
        g_sb_error_handler->check_epcic();
        console_puts("[EH] epcic_internal\n");
    }
    return 0;
}

static inline void route_irq(sb_irq_callback *c)
{
    if (c != 0)
        c->m_table->route(c->m_irq, 0);
}

static inline void unmask_ioif_errors(sb_error_handler *h)
{
    if (!h->m_io->is_chip_type4()) {
        h->reg(0xD804) |= 0x13F0000;
        h->reg(0xD114) = 12;
    }
}

int sb_error_handler::start()
{
    int level = m_level;
    if (level == 0 || m_started)
        return -11;
    m_started = true;
    if (level != 1) {
        console_puts("sb_error_handler started. level:");
        g_console.set_base(10);
        put_long(m_level);
        console_puts("\n");
    }
    reg(0x80304) = 0;
    if (!m_io->is_chip_type4()) {
        reg(0xD804) &= 0xFEC0FFFF;
        reg(0xD114) &= 0xFFFFFFF0;
    }
    mask_pciex();
    volatile u32 *cs = &reg(0x80310);
    *cs &= ~0x8000;
    route_irq(m_irq0);
    route_irq(m_irq1);
    route_irq(m_irq3);
    route_irq(m_irq5);
    route_irq(m_irq2);
    route_irq(m_irq4);
    char *base = (char *)m_io->m_sb_base;
    volatile u32 *a = (volatile u32 *)((u64)(base + 0x1190) | 0x8000000000000000UL);
    volatile u32 *b = (volatile u32 *)((u64)(base + 0x1188) | 0x8000000000000000UL);
    volatile u32 *c = (volatile u32 *)((u64)(base + 0x11A8) | 0x8000000000000000UL);
    base += 0x80000;
    *a = (*a & ~0x30) | 0x20;
    *b = 0xF3F2F100;
    *c = (*c & ~0x70) | 0x70;
    volatile u32 *t0 = (volatile u32 *)((u64)(base + 0x260) | 0x8000000000000000UL);
    volatile u32 *t1 = (volatile u32 *)((u64)(base + 0x264) | 0x8000000000000000UL);
    volatile u32 *t2 = (volatile u32 *)((u64)(base + 0x268) | 0x8000000000000000UL);
    volatile u32 *t3 = (volatile u32 *)((u64)(base + 0x26C) | 0x8000000000000000UL);
    volatile u32 *t4 = (volatile u32 *)((u64)(base + 0x270) | 0x8000000000000000UL);
    volatile u32 *t5 = (volatile u32 *)((u64)(base + 0x274) | 0x8000000000000000UL);
    volatile u32 *t6 = (volatile u32 *)((u64)(base + 0x278) | 0x8000000000000000UL);
    volatile u32 *t7 = (volatile u32 *)((u64)(base + 0x27C) | 0x8000000000000000UL);
    *t0 = 0x7FFFFF00;
    *t1 = 0x7FFFFF00;
    *t2 = 0x7FFFFF00;
    *t3 = 0x7FFFFF00;
    *t4 = 0x7FFFFF00;
    *t5 = 0x7FFFFF00;
    *t6 = 0x7FFFFF00;
    *t7 = 0x7FFFFF00;
    *(volatile u32 *)((u64)(base + 0x250) | 0x8000000000000000UL) |= 2;
    if (m_level > 2) {
        for (u64 i = 0; i != 64; i++)
            if ((m_sources >> i) & 1)
                enable_source(i);
        unmask_ioif_errors(this);
    } else
        unmask_ioif_errors(this);
    unmask_pciex();
    reg(0x80304) = -1;
    return 0;
}

static inline void disconnect_irq(sb_irq_callback *c)
{
    if (c != 0)
        c->m_table->disconnect(c->m_irq);
}

int sb_error_handler::stop()
{
    if (!m_started)
        return -11;
    if (m_level > 2) {
        for (u64 i = 0; i != 64; i++)
            if ((m_sources >> i) & 1)
                disable_source(i);
    }
    if (!m_io->is_chip_type4()) {
        reg(0xD804) &= 0xFEC0FFFF;
        reg(0xD114) &= 0xFFFFFFF0;
    }
    mask_pciex();
    reg(0x80304) = 0;
    disconnect_irq(m_irq0);
    disconnect_irq(m_irq1);
    disconnect_irq(m_irq3);
    disconnect_irq(m_irq5);
    disconnect_irq(m_irq2);
    disconnect_irq(m_irq4);
    m_started = false;
    reg(0x80310) |= 0x8000;
    return 0;
}

void sb_error_handler::release()
{
    stop();
    if (m_irq0 != 0) {
        delete m_irq0;
        m_irq0 = 0;
    }
    if (m_irq1 != 0) {
        delete m_irq1;
        m_irq1 = 0;
    }
    if (!m_io->is_chip_type4()) {
        if (m_irq3 != 0) {
            delete m_irq3;
            m_irq3 = 0;
        }
        if (m_irq2 != 0) {
            delete m_irq2;
            m_irq2 = 0;
        }
    }
    if (m_io->is_chip_type1()) {
        if (m_irq5 != 0) {
            delete m_irq5;
            m_irq5 = 0;
        }
        if (m_irq4 != 0) {
            delete m_irq4;
            m_irq4 = 0;
        }
    }
}

sb_error_handler::~sb_error_handler()
{
    release();
}
