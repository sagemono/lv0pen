#define PATAC_DRIVER_UNIT
#include "iosys_patac.h"
#include "iosys_sb_epcic.h"
#include "memory_segment.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;
static second_unit s_second_unit;

static inline void *table_lookup(const linear_table_detail::table *t, u64 id)
{
    bool in = id <= t->last_id();
    if (!__builtin_expect(in, 1) || __builtin_expect(t->is_available(id), 0))
        return 0;
    return t->at(id);
}

#define PATAC_DEBUG (g_encdec_debug > 0)

inline __attribute__((used)) void sb_patac::print(const char *s)
{
    serial_write(s, strlen(s));
}

template <typename T>
static inline void format_num(char *buf, T v, u32 digits, u32 base)
{
    if (digits > 63)
        digits = 63;
    buf[digits] = 0;
    for (T i = 0; digits != 0; i++) {
        T x = v;
        for (T k = 0; k < i; k++)
            x /= base;
        digits--;
        x %= base;
        buf[digits] = x <= 9 ? x + '0' : x + 'a' - 10;
    }
}

inline __attribute__((used)) void sb_patac::print_num(u64 v, u32 digits, u32 base)
{
    char buf[64];
    format_num<u64>(buf, v, digits, base);
    print(buf);
}

inline __attribute__((used)) void sb_patac::clear_interrupt()
{
    u32 v = *patac_reg(m_ata_regs, SCC_DMA_INTST);
    if (PATAC_DEBUG) {
        console_puts("ClearPATACInterrupt Call:");
        put_long(v);
        console_puts("\n");
    }
    volatile u32 *r = patac_reg(m_ata_regs, SCC_DMA_INTST);
    *r = v;
    patac_eieio();
    (void)*r;
}

void sb_patac::enable_interrupt(u32 mask)
{
    volatile u32 *r = patac_reg(m_ata_regs, SCC_DMA_INTMASK);
    *r = mask;
    patac_eieio();
    u32 v = *r;
    if (PATAC_DEBUG) {
        console_puts("EnablePATACInterrupt MASK:");
        put_long(v);
        console_puts("\n");
    }
}

int sb_patac::set_prd_table(u32 sb_addr, u32 size)
{
    if (PATAC_DEBUG) {
        console_puts("PRD_table Make SB_Addr:");
        put_long(sb_addr);
        console_puts(" size:");
        put_long(size);
        console_puts("\n");
    }
    u32 i = 0;
    for (; size > 0x10000; i++) {
        u8 *e = m_prd + 8 * i;
        *(u32 *)e = sb_addr;
        *(u16 *)(e + 4) = 0;
        *(u16 *)(e + 6) = 0;
        if (PATAC_DEBUG) {
            console_puts("PRD_table ");
            put_long(i);
            console_puts(" BaseAdd:0x");
            g_console.set_base(16);
            put_long(*(u32 *)(m_prd + 8 * i));
            console_puts(" ByteCount:0x");
            g_console.set_base(16);
            put_long(*(u16 *)(m_prd + 8 * i + 6));
            console_puts("\n");
        }
        size -= 0x10000;
        sb_addr += 0x10000;
        if (i == 511) {
            if (PATAC_DEBUG)
                console_puts("<<<ERROR>>> PRD overflow\n");
            return 0;
        }
    }
    u8 *prd = m_prd;
    u8 *e = prd + 8 * i;
    *(u32 *)e = sb_addr;
    if (size == 0x10000)
        *(u16 *)(e + 6) = 0;
    else
        *(u16 *)(e + 6) = size;
    *(u16 *)(e + 4) = 0x8000;
    if (PATAC_DEBUG) {
        console_puts("PRD_table ");
        put_long(i);
        console_puts(" BaseAdd:0x");
        g_console.set_base(16);
        put_long(*(u32 *)(m_prd + 8 * i));
        console_puts(" ByteCount:0x");
        g_console.set_base(16);
        put_long(*(u16 *)(m_prd + 8 * i + 6));
        console_puts(" EOT\n");
        prd = m_prd;
    }
    for (u32 k = 0; 8 * (i + 1) > k; k += 4) {
        u8 t = prd[k];
        prd[k] = prd[k + 3];
        prd[k + 3] = t;
        t = prd[k + 1];
        prd[k + 1] = prd[k + 2];
        prd[k + 2] = t;
    }
    return 1;
}

void sb_patac::release()
{
    if (m_dma_regs != 0)
        m_dev->unmap_mmio_mapping(m_dma_regs);
    if (m_ctrl_regs != 0)
        m_dev->unmap_mmio_mapping(m_ctrl_regs);
    if (m_ata_regs != 0)
        m_dev->unmap_mmio_mapping(m_ata_regs);
    if (m_prd_region != 0)
        m_dev->release(m_prd_region);
    if (m_irq != 0)
        m_dev->free_irq((ioif_irq *)m_irq, m_irq_prio);
    volatile ata_port *o = m_owner;
    if (o->m_hotplug) {
        if (o->m_gpio2) {
            if (m_gpio2 != 0) {
                if (o->m_drive == 0) {
                    m_gpio2->disable_irq(2);
                    o = m_owner;
                } else if (o->m_drive == 1) {
                    m_gpio2->disable_irq(0);
                    o = m_owner;
                }
            }
        } else if (m_gpio != 0) {
            if (o->m_drive == 0) {
                m_gpio->disable_irq(2);
                o = m_owner;
            } else if (o->m_drive == 1) {
                m_gpio->disable_irq(0);
                o = m_owner;
            }
        }
    }
    if (o->m_media_irq && o->m_drive == 0) {
        if (o->m_gpio2) {
            if (m_gpio2 != 0)
                m_gpio2->disable_irq(6);
        } else if (m_gpio != 0) {
            m_gpio->disable_irq(6);
        }
        if (m_media_irq != 0)
            m_dev->free_irq(m_media_irq, 49);
    }
    delete (patac_timer *)m_acte_timer;
    delete (patac_timer *)m_cmd_timer;
    delete (patac_timer *)m_timer;
}

sb_patac::~sb_patac()
{
    release();
}

extern const u8 g_udma_timing[];

void sb_patac::set_udma_mode(unsigned int drive, u8 mode)
{
    bool new_rev = m_bus->chip_id_word() - 0x1000101 > 1;
    const u8 *t;
    if ((u8)drive == 0) {
        if (PATAC_DEBUG) {
            console_puts("SetUDMAMode Master Mode ");
            put_long(mode);
            console_puts("\n");
        }
        t = g_udma_timing;
        u64 base = m_ctrl_regs->m_ea;
        u32 b = t[mode + 7];
        *patac_reg(base, SCC_CTL_MDMACT) = t[mode];
        *patac_reg(base, SCC_CTL_MCRCST) = b;
        if (new_rev)
            *patac_reg(base, SCC_CTL_TDVHSEL) = (*patac_reg(base, SCC_CTL_TDVHSEL) & ~1u) | t[mode + 28];
    } else if ((u8)drive == 1) {
        if (PATAC_DEBUG) {
            console_puts("SetUDMAMode Slave Mode ");
            put_long(mode);
            console_puts("\n");
        }
        t = g_udma_timing;
        u64 base = m_ctrl_regs->m_ea;
        u32 b = t[mode + 7];
        *patac_reg(base, SCC_CTL_SDMACT) = t[mode];
        *patac_reg(base, SCC_CTL_SCRCST) = b;
        if (new_rev)
            *patac_reg(base, SCC_CTL_TDVHSEL) = (*patac_reg(base, SCC_CTL_TDVHSEL) & ~4u) | (t[mode + 28] << 2);
    } else {
        t = g_udma_timing;
    }
    *patac_reg(m_ctrl_regs->m_ea, SCC_CTL_UDENVT) = (t[mode + 14] << 16) | t[mode + 21];
    patac_eieio();
}

void sb_patac::init_controller()
{
    ioif *bus = m_bus;
    m_owner->m_sata = 0;
    u32 rev = bus->chip_id_word();
    if (rev - 0x1000101 <= 1) {
        volatile u32 *r = patac_reg(m_ctrl_regs, SCC_CTL_CCKCTRL);
        *r = 0x20000;
        *r = 0x20002;
        *r = 0x20103;
        *r = 0x30103;
        patac_eieio();
    } else if ((rev & 0xFF000000) == 0x3000000 || m_bus->is_chip_type4()) {
        volatile iosys_mapped_region *ctrl = m_ctrl_regs;
        volatile u32 *r = patac_reg(ctrl->m_ea, SCC_CTL_CCKCTRL);
        volatile ata_port *o = m_owner;
        o->m_sata = 1;
        *r = 0x20000;
        patac_udelay(o->m_tb_clk, 100);
        r = patac_reg(ctrl->m_ea, SCC_CTL_CCKCTRL);
        *r = 0x20100;
        *r = 0x30100;
        do
            patac_udelay(o->m_tb_clk, 10);
        while (!(*patac_reg(ctrl->m_ea, SCC_CTL_CCKCTRL) & 0x10000));
        volatile iosys_mapped_region *c;
        if (m_bus->is_chip_type4()) {
            u32 v = 0x2200;
            if (rev - 0x4000100 <= 1)
                v = 0x8800;
            c = m_ctrl_regs;
            volatile ata_port *o = m_owner;
            u64 base = c->m_ea;
            *patac_reg(base, 48) = v;
            *patac_reg(base, 52) = (o->m_timing & 0x1F001F) | 0x800060;
            u32 ctl = rev - 0x4000100 <= 1 ? 0 : 7;
            *patac_reg(c->m_ea, 56) = ctl;
        } else {
            c = m_ctrl_regs;
            volatile ata_port *o = m_owner;
            u64 base = c->m_ea;
            *patac_reg(base, 48) = 0x10028;
            *patac_reg(base, 52) = o->m_timing;
        }
        *patac_reg(c->m_ea, SCC_CTL_CCKCTRL) = 0x30100;
        patac_eieio();
    } else {
        volatile u32 *r = patac_reg(m_ctrl_regs, SCC_CTL_CCKCTRL);
        *r &= ~0x20000u;
        *r = 2;
        *r = 0x103;
        *r = 0x10103;
        patac_eieio();
    }
}

u8 sb_patac::read_lba_high()
{
    return *patac_reg(m_ata_regs, SCC_ATA_LBAH);
}

u8 sb_patac::read_lba_mid()
{
    return *patac_reg(m_ata_regs, SCC_ATA_LBAM);
}

u8 sb_patac::read_lba_low()
{
    return *patac_reg(m_ata_regs, SCC_ATA_LBAL);
}

u16 sb_patac::read_data()
{
    return *patac_reg(m_ata_regs, SCC_ATA_DATA);
}

void sb_patac::write_command(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_STATUS) = v;
}

void sb_patac::write_device_head(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_DEVICE) = v;
}

void sb_patac::set_led(int a, int b)
{
    *patac_reg(m_ata_regs, 264) = ((a << 4) & 0xF0) | (b & 0xF);
    patac_eieio();
}

void sb_patac::write_device(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_DEVICE) = v;
}

void sb_patac::write_byte_count_high(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_LBAH) = v;
}

void sb_patac::write_byte_count_low(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_LBAM) = v;
}

void sb_patac::write_lba_high(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_LBAH) = v;
}

void sb_patac::write_lba_mid(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_LBAM) = v;
}

void sb_patac::write_lba_low(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_LBAL) = v;
}

void sb_patac::write_count(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_NSECT) = v;
}

void sb_patac::write_feature(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_ERR) = v;
}

void sb_patac::write_data(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_DATA) = v;
}

void sb_patac::assert_reset()
{
    *patac_reg(m_ctrl_regs, SCC_CTL_CCKCTRL) |= CCKCTRL_ATARESET;
    patac_eieio();
}

void sb_patac::release_reset()
{
    *patac_reg(m_ctrl_regs, SCC_CTL_CCKCTRL) &= ~(u32)CCKCTRL_ATARESET;
    patac_eieio();
}

int sb_patac::media_interrupt(ata_port *port)
{
    if (PATAC_DEBUG)
        console_puts("_media_interrupt_handler.\n");
    ata_owner_media_changed(port->m_owner, port);
    return 0;
}

int sb_patac::set_dma(u8 read, void *buf, u32 size)
{
    u32 sb = m_buf_sb;
    if (PATAC_DEBUG) {
        console_puts("SetDMA EAddr:0x");
        put_long((u64)buf);
        console_puts(" size:");
        put_long(size);
        console_puts(" SBAddr:0x");
        put_long(sb);
        console_puts("\n");
    }
    if (set_prd_table(sb, size) != 1) {
        if (PATAC_DEBUG)
            console_puts("set_PRD_table fail\n");
        return 0;
    }
    u64 base = m_ata_regs->m_ea;
    *patac_reg(base, SCC_DMA_PTERADD) = sb;
    *patac_reg(base, SCC_DMA_TABLE_OFS) = m_prd_sb;
    *patac_reg(base, SCC_DMA_CMD) = read != 0 ? 8 : 0;
    patac_eieio();
    return 1;
}

void sb_patac::start_timeout(u64 ticks)
{
    if (m_timer_armed)
        timer_list_remove(m_timer_list, m_timer);
    m_timer_list = patac_cpu_timers();
    patac_timer *t = (patac_timer *)m_timer;
    u64 tb = patac_tb();
    u64 d = m_owner->m_tb_clk;
    d *= ticks;
    t->m_deadline = tb + d;
    timer_list_add(m_timer_list, t);
    m_timer_armed = 1;
}

void sb_patac::reset_off()
{
    *patac_reg(m_ata_regs, SCC_ATA_ALTSTATUS) = 0;
    patac_eieio();
}

void sb_patac::reset_on()
{
    *patac_reg(m_ata_regs, SCC_ATA_ALTSTATUS) = 4;
    patac_eieio();
}

void sb_patac::set_current_buffer(u64 ea, u32 sb)
{
    m_buf_ea = ea;
    m_buf_sb = sb;
    if (PATAC_DEBUG) {
        console_puts("SetCurBuff::EA_Data_Buff_Addr :0x");
        put_long(m_buf_ea);
        console_puts("\n");
        if (PATAC_DEBUG) {
            console_puts("SetCurBuff::SBA_Data_Buff_Addr:0x");
            put_long(m_buf_sb);
            console_puts("\n");
        }
    }
}

static inline void flush_ata(volatile u32 *r)
{
    patac_eieio();
    (void)*r;
    patac_eieio();
}

void sb_patac::delay_long()
{
    volatile u32 *r = patac_reg(m_ata_regs, 28);
    for (int i = 0; i < 25; i++)
        flush_ata(r);
}

void sb_patac::delay_short()
{
    volatile u32 *r = patac_reg(m_ata_regs, 28);
    flush_ata(r);
    flush_ata(r);
}

int sb_patac::dma_buffer(u64 ea, u64 lpar, u64 size, u64 *sb)
{
    *sb = m_dev->bus_of(lpar, ea);
    u64 avail = m_dev->contiguous_of(lpar, ea);
    if (*sb == 0 || avail == 0)
        return -4;
    if (avail < size)
        return -13;
    if (PATAC_DEBUG) {
        console_puts("DMA_Buff::EA_Addr:       0x");
        g_console.set_base(16);
        put_long(ea);
        console_puts("\n");
        if (PATAC_DEBUG) {
            console_puts("DMA_Buff::EA_region_Size:0x");
            g_console.set_base(16);
            put_long(avail);
            console_puts("\n");
            if (__builtin_expect(PATAC_DEBUG, 1)) {
                console_puts("DMA_Buff::SB_Buff_Addr:  0x");
                g_console.set_base(16);
                put_long(*sb);
                console_puts("\n");
            }
        }
    }
    return 0;
}

void sb_patac::start_dma(u8 read)
{
    if (PATAC_DEBUG) {
        console_puts("StartDMA Start SBATA Interrupt Status ");
        put_long(*patac_reg(m_ata_regs, SCC_DMA_INTST));
        console_puts("\n");
    }
    m_cmd_timer_list = patac_cpu_timers();
    patac_timer *t = (patac_timer *)m_cmd_timer;
    u64 tb = patac_tb();
    t->m_deadline = tb + m_owner->m_tb_clk * 30000000;
    timer_list_add(m_cmd_timer_list, t);
    u32 cmd = read != 0 ? 9 : 1;
    volatile ata_port *o = m_owner;
    o->m_dma_irqs = 0;
    o->m_ata_irq = 0;
    __asm__ volatile("sync" ::: "memory");
    volatile u32 *r = patac_reg(m_ata_regs, SCC_DMA_CMD);
    *r = cmd;
    u32 v = *r;
    if (PATAC_DEBUG) {
        console_puts("***Start Kick DMA BMID_OFST_QCHCD ");
        put_long(v);
        console_puts(" INT MASK:");
        put_long(*patac_reg(m_ata_regs, SCC_DMA_INTMASK));
        console_puts("\n");
    }
}

static inline void phy_wait(sb_patac *p)
{
    while (*patac_reg(p->m_ctrl_regs, 60) & 0x100000)
        ;
}

static inline void phy_write(sb_patac *p, u32 v)
{
    phy_wait(p);
    *patac_reg(p->m_ctrl_regs, 60) = v;
    phy_wait(p);
}

void sb_patac::phy_setup()
{
    if (!m_bus->is_chip_type4())
        return;
    if (m_bus->chip_id_word() - 0x4000100 > 1)
        return;
    u32 last;
    if (m_port == 1) {
        phy_write(this, 0x2C0000);
        (void)*patac_reg(m_ctrl_regs, 60);
        phy_write(this, 0x4CA201);
        phy_write(this, 0x4CB127);
        phy_write(this, 0x4CB281);
        phy_write(this, 0x4CC50F);
        phy_write(this, 0x4CBC0C);
        phy_write(this, 0x4CC604);
        *patac_reg(m_ctrl_regs, 48) = 0x2200;
        phy_write(this, 0x4CB167);
        last = 0x240000;
    } else {
        phy_write(this, 0x2E0000);
        (void)*patac_reg(m_ctrl_regs, 60);
        phy_write(this, 0x4EB127);
        phy_write(this, 0x4EB281);
        phy_write(this, 0x4EC50F);
        phy_write(this, 0x4EBC0C);
        phy_write(this, 0x4EC604);
        *patac_reg(m_ctrl_regs, 48) = 0x2200;
        phy_write(this, 0x4EB167);
        last = 0x260000;
    }
    phy_wait(this);
    *patac_reg(m_ctrl_regs, 60) = last;
    (void)*patac_reg(m_ctrl_regs, 60);
}

void sb_patac::hex_dump(const u8 *p, int len)
{
    char text[17];
    char hex[80];
    if (g_encdec_debug >= 0)
        console_puts("Hex dump  00 01 02 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f");
    u32 col = 0;
    text[0] = 0;
    u32 block = 0;
    u32 off = 0;
    while (len != 0) {
        int n = len > 256 ? 256 : len;
        for (int i = 0; i != n; i++) {
            if ((i & 0xF) == 0) {
                text[col] = 0;
                format_num<u32>(hex, (block << 8) + i, 8, 16);
                if (g_encdec_debug >= 0) {
                    console_puts(" ");
                    console_puts(text);
                    console_puts("\n");
                    console_puts(hex);
                    console_puts(" ");
                }
                col = 0;
                text[0] = 0;
            }
            format_num<u32>(hex, p[off], 2, 16);
            if (g_encdec_debug >= 0) {
                console_puts(" ");
                console_puts(hex);
            }
            text[col++] = (u8)(p[off] - 32) > 94 ? '.' : p[off];
            off++;
        }
        len -= n;
        block++;
    }
    text[col] = 0;
    for (u32 k = 0; k < 16 - col; k++)
        if (g_encdec_debug >= 0)
            console_puts("   ");
    if (g_encdec_debug >= 0) {
        console_puts(" ");
        console_puts(text);
        console_puts("\n");
    }
}

static inline void put_int(int v)
{
    put_long(v);
}

void sb_patac::dump_registers(ata_port *port)
{
    volatile ata_port *p = port;
    u32 dev = *patac_reg(p->m_patac->m_ata_regs, SCC_ATA_DEVICE);
    if (g_encdec_debug >= 0) {
        console_puts("Device Reg:0x");
        g_console.set_base(16);
        put_long((u8)dev);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0)
        console_puts("MASTER\n");
    if (g_encdec_debug >= 0) {
        console_puts(" ID_Sirial:");
        console_puts(port->m_id_serial[0]);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts(" ID_Product:");
        console_puts(port->m_id_product[0]);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts(" FW_revision:");
        console_puts(port->m_id_firmware[0]);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0)
        console_puts("SLAVE\n");
    if (g_encdec_debug >= 0) {
        console_puts(" ID_Sirial:");
        console_puts(port->m_id_serial[1]);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts(" ID_Product:");
        console_puts(port->m_id_product[1]);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts(" FW_revision:");
        console_puts(port->m_id_firmware[1]);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts("ATA fe:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.feature);
        console_puts(" sc:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.count);
        console_puts(" ll:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.lba_low);
        console_puts(" lm:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.lba_mid);
        console_puts(" lh:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.lba_high);
        console_puts(" dv:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.device);
        console_puts(" cm:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.command);
        console_puts(" ex:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.lba48);
        console_puts(" pt:0x");
        g_console.set_base(16);
        put_int(p->m_last_tf.protocol);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts("Packet Dump len:");
        g_console.set_base(16);
        put_int(p->m_last_packet.cdb_len);
        console_puts("\n");
    }
    p->m_patac->hex_dump(port->m_last_packet.cdb, p->m_last_packet.cdb_len);
    if (g_encdec_debug >= 0) {
        console_puts("Packet Proto:");
        g_console.set_base(16);
        put_int(p->m_last_packet.protocol);
        console_puts("\n");
    }
    p->m_status_reg = (u8)*patac_reg(p->m_patac->m_ata_regs, SCC_ATA_ALTSTATUS);
    p->m_error_reg = (u8)*patac_reg(p->m_patac->m_ata_regs, SCC_ATA_ERR);
    if (g_encdec_debug >= 0) {
        console_puts("ATA/ATAPI Error Reg:");
        g_console.set_base(16);
        put_long((u32)p->m_error_reg);
        console_puts(" AltStatus Reg:");
        put_long((u32)p->m_status_reg);
        console_puts("\n");
    }
    u32 st = *patac_reg(p->m_patac->m_ata_regs, SCC_DMA_INTST);
    if (g_encdec_debug >= 0) {
        console_puts("Atapi/Ata Interrupt: TIMEOUT Status ");
        put_long(st);
        console_puts("\n");
    }
    if (p->m_patac->m_port == 1) {
        if (g_encdec_debug >= 0)
            console_puts("Device: PATAC0\n");
        dump_interrupts(12);
    } else if (p->m_patac->m_port == 2) {
        if (g_encdec_debug >= 0)
            console_puts("Device: PATAC1\n");
        dump_interrupts(13);
    }
}

static inline void stop_dma(sb_patac *t)
{
    if (t->m_acte_timer_armed)
        timer_list_remove(t->m_acte_timer_list, t->m_acte_timer);
    timer_list_remove(t->m_cmd_timer_list, t->m_cmd_timer);
    volatile ata_port *o = t->m_owner;
    u64 base = t->m_ata_regs->m_ea;
    o->m_dma_irqs = 0;
    o->m_ata_irq = 0;
    *patac_reg(base, 0) &= ~1u;
    patac_eieio();
}

static inline void port_failed(ata_port *port, int status)
{
    volatile ata_port *p = port;
    p->m_status = status;
    ata_owner_complete(p->m_owner, port);
    if (p->m_done_pending) {
        p->m_done_pending = 0;
        p->m_done(p->m_done_arg, p->m_result);
    }
}

void sb_patac::timeout_handler_cmd(ata_port *port)
{
    volatile ata_port *p = port;
    if (g_encdec_debug >= 0)
        console_puts("TimeOutHandler_cmd Called\n");
    pata_port *owner = p->m_owner;
    (void)owner;
    sb_patac *patac = p->m_patac;
    p->m_interrupts = 1;
    sb_patac *dump = p->m_patac;
    patac->m_timer_armed = 0;
    dump->dump_registers(port);
    port_failed(port, 0x2040000);
}

void sb_patac::timeout_handler_dma(ata_port *port)
{
    volatile ata_port *p = port;
    if (g_encdec_debug >= 0)
        console_puts("TimeOutHandler_dma Called\n");
    pata_port *owner = p->m_owner;
    (void)owner;
    p->m_interrupts = 1;
    p->m_patac->dump_registers(port);
    u32 v = *patac_reg(p->m_patac->m_ata_regs, SCC_DMA_STATUS);
    if (g_encdec_debug >= 0) {
        console_puts("QCHSD :0x");
        g_console.set_base(16);
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_ata_regs, SCC_DMA_PTERADD);
    if (g_encdec_debug >= 0) {
        console_puts("PTERADD :0x");
        g_console.set_base(16);
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_ctrl_regs, SCC_CTL_MODEREG);
    if (g_encdec_debug >= 0) {
        console_puts("MODEREG :0x");
        g_console.set_base(16);
        put_long(v);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts("DMA complete: ");
        put_long((u32)p->m_dma_irqs);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts("EA_Data_Buff_Addr :0x");
        put_long(p->m_patac->m_buf_ea);
        console_puts("\n");
    }
    if (g_encdec_debug >= 0) {
        console_puts("SBA_Data_Buff_Addr:0x");
        put_long(p->m_patac->m_buf_sb);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_dma_regs, 16);
    if (g_encdec_debug >= 0) {
        console_puts("PATAC ACTE0 :0x");
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_dma_regs, 20);
    if (g_encdec_debug >= 0) {
        console_puts("PATAC ACTE1 :0x");
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_dma_regs, 24);
    if (g_encdec_debug >= 0) {
        console_puts("PATAC ACTE2 :0x");
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_dma_regs, 400);
    if (g_encdec_debug >= 0) {
        console_puts("Initiator Agent State 0x");
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_ctrl_regs, SCC_CTL_MAEA0);
    if (g_encdec_debug >= 0) {
        console_puts("Master Access Error Address 0x");
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_ctrl_regs, SCC_CTL_MAEC0);
    if (g_encdec_debug >= 0) {
        console_puts("Master Access Error Command 0x");
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_ctrl_regs, SCC_CTL_ECMODE);
    if (g_encdec_debug >= 0) {
        console_puts("Endian conversion mode 0x");
        put_long(v);
        console_puts("\n");
    }
    v = *patac_reg(p->m_patac->m_ata_regs, SCC_DMA_TABLE_OFS);
    if (g_encdec_debug >= 0) {
        console_puts("QCHPRD  Reg:0x");
        put_long(v);
        console_puts("\n");
    }
    p->m_patac->hex_dump(p->m_patac->m_prd, 64);
    stop_dma(p->m_patac);
    if (p->m_sata && p->m_tp->device_type(0) == 2) {
        p->m_tp->start_soft_reset();
        return;
    }
    port_failed(port, 0x2040000);
}

void sb_patac::timeout_handler_acte(ata_port *port)
{
    volatile ata_port *p = port;
    if (PATAC_DEBUG)
        console_puts("ACTEINT TimeOutHandler_cmd Called\n");
    pata_port *owner = p->m_owner;
    (void)owner;
    p->m_patac->m_acte_timer_armed = 0;
    p->m_atapi_dma = 1;
    stop_dma(p->m_patac);
    port_failed(port, 0x2040000);
}

static inline void *&partition_at(linear_table_detail::table *t, u64 id)
{
    if (__builtin_expect(t->bucket_offset(t->count - 1) + t->bucket_extent(t->count - 1) - 1 < id, 0))
        return *(void **)0;
    int i = 0;
    if ((u64)1 << t->shift <= id)
        i = 64 - cntlzd(id) - t->shift;
    linear_table_detail::bucket *b = t->buckets[i].get();
    if (__builtin_expect(b == 0, 0))
        return *(void **)0;
    return *(void **)((id - t->bucket_offset(i)) * b->stride + (u64)b->slots.get());
}

static inline int lpar_real_address(u64 addr, u64 id, u64 *real)
{
    int rc = -11;
    if (g_partition_table->bucket_offset(g_partition_table->count - 1) + g_partition_table->bucket_extent(g_partition_table->count - 1) - 1 >= id
        && !g_partition_table->is_available(id)) {
        lpar *p = (lpar *)partition_at(g_partition_table, id);
        if (p != 0) {
            segment_map *m = segments_of(p);
            if (m != 0) {
                memory_segment *seg = (memory_segment *)m->get_containing(addr, false);
                if (seg != 0) {
                    u64 off = addr - seg->m_key;
                    rc = -3;
                    if (seg->m_class_name == g_memory_segment_kind) {
                        page_store *pg = seg->m_store;
                        rc = -2;
                        if (pg != 0) {
                            *real = (u64)pg->m_pages.get()[off >> pg->m_shift] + (off & ((1UL << pg->m_shift) - 1));
                            rc = 0;
                        }
                    }
                }
            }
        }
    }
    return rc;
}

int sb_patac::translate(u64 ea, u64 lpar_id, u64 *real, u64 *len)
{
    u64 page = 1UL << m_page_shift;
    u64 off;
    if (m_page_ea > ea || (off = ea - m_page_ea, m_page_lpar != lpar_id))
        off = page;
    if (!m_owner->m_translated && off < page) {
        *len = page - off;
        goto done;
    }
    {
        iosys_mapped_region *r = m_dev->find_mapped_locked(ea);
        if (r == 0) {
            print("ATA/ATAPI TransSbAddrToPhyAddr search_dma_mapped_bus_region_by_bus_address Fail\n");
            *len = 0;
            *real = 0;
            return -13;
        }
        u64 rea = r->m_io;
        iosys_reserved_region *d = r->m_region;
        m_page_ea = m_dev->bus_of(lpar_id, rea);
        u64 shift = d->m_shift;
        u64 size = 1UL << shift;
        u64 skip = size * ((ea - m_page_ea) / size);
        m_page_shift = shift;
        m_page_ea += skip;
        off = ea - m_page_ea;
        u64 addr = rea + skip;
        *len = size - off;
        int rc = lpar_real_address(addr, lpar_id, &m_page_sb);
        if (rc != 0) {
            if (lpar_id != 0) {
                print("ATA/ATAPI TransSbAddrToPhyAddr get_physical_address Fail 0x:");
                print_num(rc, 16, 16);
                print("\n");
                *len = 0;
                *real = 0;
                return -13;
            }
            m_page_sb = addr;
            *len = size - off % size;
        }
        m_page_lpar = lpar_id;
        m_owner->m_translated = 0;
    }
done:
    *real = off + m_page_sb;
    return 0;
}

static inline void enable_mask(u64 base, u32 mask)
{
    volatile u32 *r = patac_reg(base, 16);
    *r = mask;
    patac_eieio();
    u32 m = *r;
    if (PATAC_DEBUG) {
        console_puts("EnablePATACInterrupt MASK:");
        put_long(m);
        console_puts("\n");
    }
}

void sb_patac::clear_patac_interrupt()
{
    u32 v = *patac_reg(m_ata_regs, SCC_DMA_INTST);
    if (PATAC_DEBUG) {
        console_puts("ClearPATACInterrupt Call:");
        put_long(v);
        console_puts("\n");
    }
    u64 base = m_ata_regs->m_ea;
    volatile u32 *intst = patac_reg(base, 20);
    *intst = v;
    patac_eieio();
    (void)*intst;
    volatile ata_port *o = m_owner;
    o->m_ata_irq = 0;
    (void)o->m_ata_irq;
    if (*patac_reg(base, 4) & 0x20000) {
        if (m_port == 1) {
            if (!o->m_no_message) {
                ata_owner_cable_message(o->m_owner, 0, const_cast<ata_port *>(o), "PATAC0:Cable Not Connect");
                print("Device: PATAC0:Cable Not Connect\n");
                o = m_owner;
            }
        } else if (m_port == 2) {
            ata_owner_cable_message(o->m_owner, 1, const_cast<ata_port *>(o), "PATAC1:Cable Not Connect");
            print("Device: PATAC1:Cable Not Connect\n");
            o = m_owner;
        }
        o->m_no_cable = 1;
    } else {
        o->m_no_cable = 0;
        if (o->m_sata)
            enable_mask(base, 0x10003);
        else
            enable_mask(base, 3);
    }
    patac_eieio();
}

static inline bool is_dma_command(volatile ata_port *p)
{
    return p->m_cmd == 1 || p->m_cmd == 3 || p->m_cmd == 5 || p->m_cmd == 6 || p->m_cmd == 7
           || p->m_cmd == 8 || p->m_cmd == 16 || p->m_cmd == 12;
}

int sb_patac::handle_interrupt(ata_port *port)
{
    volatile ata_port *p = port;
    p->m_status = 0;
    u32 st = *patac_reg(m_ata_regs, SCC_DMA_INTST);
    if (PATAC_DEBUG) {
        console_puts("Atapi/Ata Interrupt: Status ");
        put_long(st);
        console_puts("\n");
    }
    if (m_owner->m_sata && (st & 0x10000)) {
        sb_patac *patac = p->m_patac;
        *patac_reg(p->m_patac->m_ata_regs, SCC_DMA_INTST) = 0x10000;
        patac_eieio();
        (void)*patac_reg(p->m_patac->m_ata_regs, SCC_DMA_INTST);
        volatile u32 *r = patac_reg(patac->m_ata_regs, 260);
        u32 e = *r;
        *r = e;
        patac_eieio();
        patac_lwsync();
        if (e & 0x4000000)
            p->m_atapi_dma = 1;
        if (e & 0x2000000)
            p->m_atapi_dma = 1;
        if (e & 0x1000000)
            p->m_atapi_dma = 1;
        if (e & 0x800000)
            p->m_atapi_dma = 1;
        if (e & 0x400000)
            p->m_atapi_dma = 1;
        if (e & 0x200000)
            p->m_atapi_dma = 1;
        if (e & 0x40000)
            p->m_atapi_dma = 1;
        if (e & 0x20000)
            p->m_atapi_dma = 1;
        if (e & 0x10000)
            p->m_atapi_dma = 1;
        if (e & 0x800)
            p->m_atapi_dma = 1;
        if (e & 0x400)
            p->m_atapi_dma = 1;
        if (e & 0x200)
            p->m_atapi_dma = 1;
        if (e & 0x100)
            p->m_atapi_dma = 1;
        if (e & 2)
            p->m_atapi_dma = 1;
        return 1;
    }
    if ((st & 2) || p->m_ata_irq != 0) {
        p->m_ata_irq = 1;
        u32 status = (u8)*patac_reg(m_ata_regs, SCC_ATA_STATUS);
        p->m_status_reg = status;
        if (status & 1) {
            p->m_error_reg = (u8)*patac_reg(p->m_patac->m_ata_regs, SCC_ATA_ERR);
            if ((p->m_error_reg & 0x80) && p->m_kind == 1)
                p->m_atapi_dma = 1;
            p->m_status = (p->m_status_reg << 8) | p->m_error_reg | 0x2000000;
            p->m_patac->clear_interrupt();
            if (is_dma_command(p))
                stop_dma(p->m_patac);
            if (p->m_cmd != 2 && p->m_cmd != 4 && p->m_cmd != 17 && p->m_cmd != 18
                && p->m_cmd != 11 && p->m_cmd != 13 && p->m_cmd != 14 && p->m_cmd != 15)
                return 0;
        } else {
            if (is_dma_command(p)) {
                if (!(st & 1) && p->m_dma_irqs == 0) {
                    if (!(st & 4)) {
                        sb_patac *t = p->m_patac;
                        if (t->m_acte_timer_armed)
                            timer_list_remove(t->m_acte_timer_list, t->m_acte_timer);
                        t->m_acte_timer_list = patac_cpu_timers();
                        u64 tb = patac_tb();
                        *(u64 *)t->m_acte_timer = tb + t->m_owner->m_tb_clk * 1000000;
                        timer_list_add(t->m_acte_timer_list, t->m_acte_timer);
                        t->m_acte_timer_armed = 1;
                        if (PATAC_DEBUG)
                            console_puts("Interrupt ACTINT_TRANSPARENT Wait\n");
                        return 1;
                    }
                    p->m_atapi_dma = 1;
                    stop_dma(p->m_patac);
                    p->m_patac->clear_interrupt();
                    p->m_status = 0x2040000;
                    if (PATAC_DEBUG)
                        console_puts("Interrupt DMA Fail Retry Start\n");
                    return 0;
                }
                stop_dma(p->m_patac);
                p->m_patac->clear_interrupt();
                p->m_status = 0;
            }
            if (p->m_cmd != 2 && p->m_cmd != 4 && p->m_cmd != 17 && p->m_cmd != 18
                && p->m_cmd != 13 && p->m_cmd != 14) {
                if (p->m_cmd == 11 || p->m_cmd == 15) {
                    timer_list_remove(m_timer_list, m_timer);
                    p->m_status = 0;
                    m_timer_armed = 0;
                    p->m_patac->clear_interrupt();
                }
                return 0;
            }
            p->m_status = 0;
            p->m_patac->clear_interrupt();
            if (!(status & 8)) {
                timer_list_remove(m_timer_list, m_timer);
                m_timer_armed = status & 8;
                if (PATAC_DEBUG)
                    console_puts("PIO DATA Transfer Complete\n");
                return 0;
            }
            if (p->m_kind != 1) {
                port->m_tp->transfer_pio(port,
                                         (u16)((u8)*patac_reg(p->m_patac->m_ata_regs, 48)
                                               | (u16)(*patac_reg(p->m_patac->m_ata_regs, 52) << 8)));
                return 1;
            }
            port->m_tp->transfer_pio(port, 512);
            u8 alt = *patac_reg(m_ata_regs, SCC_ATA_ALTSTATUS);
            if ((alt & 8) || (alt & 0x80))
                return 1;
            if (PATAC_DEBUG)
                console_puts("ATA PIO DATA Transfer Complete\n");
            if (alt & 1) {
                p->m_error_reg = (u8)*patac_reg(p->m_patac->m_ata_regs, SCC_ATA_ERR);
                if ((p->m_error_reg & 0x80) && p->m_kind == 1)
                    p->m_atapi_dma = 1;
                p->m_status = (p->m_status_reg << 8) | p->m_error_reg | 0x2000000;
            }
        }
        timer_list_remove(m_timer_list, m_timer);
        m_timer_armed = 0;
        return 0;
    }
    if (st & 1) {
        if (m_acte_timer_armed)
            timer_list_remove(m_acte_timer_list, m_acte_timer);
        p->m_dma_irqs++;
        *patac_reg(p->m_patac->m_ata_regs, SCC_DMA_INTST) = 1;
        patac_eieio();
        (void)*patac_reg(p->m_patac->m_ata_regs, SCC_DMA_INTST);
        patac_lwsync();
        return 1;
    }
    if (PATAC_DEBUG) {
        console_puts("Atapi/Ata Interrupt ???: Status ");
        put_long(st);
        console_puts("\n");
    }
    return 1;
}

int sb_patac::interrupt_handler(ata_port *port)
{
    volatile ata_port *p = port;
    if (PATAC_DEBUG)
        console_puts("_interrupt_handler Start.\n");
    pata_port *owner = p->m_owner;
    (void)owner;
    patac_lwsync();
    if (p->m_patac->handle_interrupt(port) == 0)
        ata_owner_complete(p->m_owner, port);
    u32 st = *patac_reg(p->m_patac->m_ata_regs, SCC_DMA_INTST);
    if (PATAC_DEBUG) {
        console_puts("Atapi/Ata Interrupt: Status ");
        put_long(st);
        console_puts("\n");
        if (PATAC_DEBUG)
            console_puts("_interrupt_handler End.\n");
    }
    patac_lwsync();
    if (p->m_done_pending) {
        p->m_done_pending = 0;
        p->m_done(p->m_done_arg, p->m_result);
    }
    patac_lwsync();
    return 0;
}

static inline int media_bit(sb_patac *t, int bit)
{
    if (t->m_owner->m_gpio2)
        return (*patac_reg(((iosys_mapped_region **)t->m_gpio2)[4], 1284) >> bit) & 1;
    return (*patac_reg(((iosys_mapped_region **)t->m_gpio)[6], 0xFF504) >> bit) & 1;
}

bool sb_patac::device_present()
{
    volatile ata_port *o = m_owner;
    if (o->m_sata) {
        if ((*patac_reg(m_ata_regs, 256) & 0xF) != 0)
            return true;
        print("Ata port:");
        print_num((u32)m_owner->m_drive, 2, 10);
        print(" Device not found.\n");
        return false;
    }
    u32 st = *patac_reg(m_ata_regs, SCC_DMA_STATUS);
    if (o->m_hotplug) {
        bool slave = (st & 0x100000) != 0;
        if (o->m_drive == 1 && !slave && media_bit(o->m_patac, 0)) {
            print("Ata port:1 Master HDD removed.\n");
            return false;
        }
        if (o->m_drive == 0 && slave && media_bit(o->m_patac, 2)) {
            print("Ata port:0 Slave HDD removed.\n");
            return false;
        }
    }
    return true;
}

static inline int print_fail(sb_patac *p, const char *msg, int v, int rc)
{
    char buf[64];
    p->print(msg);
    format_num<u64>(buf, v, 8, 16);
    p->print(buf);
    p->print("\n");
    return rc;
}

int sb_patac::connect_bus_driver()
{
    u64 addr = 0;
    if (PATAC_DEBUG)
        console_puts("ConnectBusDriver Start.\n");
    m_dev = get_ioif()->device(m_port);
    if (m_dev->map_mmio_slot_locked(0, &m_dma_regs, 0) != 0)
        return -1;
    if (m_dev->map_mmio_slot_locked(1, &m_ctrl_regs, 0) != 0)
        return -2;
    if (m_dev->map_mmio_slot_locked(2, &m_ata_regs, 0) != 0)
        return -2;
    addr = 0;
    int rc = m_dev->map_reserved(4096, &addr, &m_prd_region, 12, 0xE000000000000000UL);
    if (rc != 0)
        return print_fail(this, "ConnectBusDriver create_dma_region fail : ", rc, -2);
    m_prd = (u8 *)addr;
    m_prd_sb = m_dev->iosys_device::bus_address(addr);
    if (m_port == 2) {
        addr = 0;
        if (m_dev->map_reserved(0x10000, &addr, &m_bounce_region, 12, 0xE000000000000000UL) != 0)
            return -2;
        m_bounce = addr;
        m_bounce_sb = m_dev->iosys_device::bus_address(addr);
        m_bounce_size = 0x8000;
    } else {
        m_bounce_size = 0;
        m_bounce = 0;
        m_bounce_sb = 0;
    }
    if (m_port == 1)
        m_irq_prio = 12;
    else if (m_port == 2)
        m_irq_prio = 13;
    if (m_dev->request_irq((long (*)(void *))interrupt_handler, m_owner, m_irq_prio, (ioif_irq **)&m_irq) < 0)
        return -2;
    ioif *bus = m_bus;
    m_gpio = bus->m_bridge;
    ata_port *o = m_owner;
    if (m_gpio != 0) {
        o->m_gpio2 = 0;
    } else {
        m_gpio2 = bus->m_core;
        o->m_gpio2 = 1;
    }
    if (o->m_hotplug) {
        if (o->m_gpio2) {
            if (o->m_drive == 0) {
                m_gpio2->route_irq(2);
                o = m_owner;
            } else if (o->m_drive == 1) {
                m_gpio2->route_irq(0);
                o = m_owner;
            }
        } else if (o->m_drive == 0) {
            m_gpio->route_irq(2);
            o = m_owner;
        } else if (o->m_drive == 1) {
            m_gpio->route_irq(0);
            o = m_owner;
        }
    }
    if (o->m_media_irq && o->m_drive == 0) {
        if (PATAC_DEBUG) {
            console_puts("create media interrupt\n");
            o = m_owner;
        }
        if (o->m_gpio2)
            m_gpio2->route_irq(6);
        else
            m_gpio->route_irq(6);
        rc = m_dev->request_irq((long (*)(void *))media_interrupt, m_owner, 49, &m_media_irq);
        if (rc < 0)
            return print_fail(this, "create media interrupt handle error : ", rc, -2);
    }
    m_acte_timer_armed = 0;
    void *t = operator new(40, std::nothrow);
    if (t != 0)
        sw_timer_init(t, 0, (void (*)())timeout_handler_acte, m_owner);
    m_acte_timer = t;
    m_cmd_timer_armed = 0;
    t = operator new(40, std::nothrow);
    if (t != 0)
        sw_timer_init(t, 0, (void (*)())timeout_handler_dma, m_owner);
    m_cmd_timer = t;
    m_timer_armed = 0;
    t = operator new(40, std::nothrow);
    if (t != 0)
        sw_timer_init(t, 0, (void (*)())timeout_handler_cmd, m_owner);
    m_timer = t;
    if (PATAC_DEBUG)
        console_puts("ConnectBusDriver End.\n");
    return 0;
}

int sb_patac::initialize()
{
    if (PATAC_DEBUG)
        console_puts("InitializePATAC Start.\n");
    int rc = connect_bus_driver();
    if (rc != 0) {
        if (PATAC_DEBUG) {
            console_puts("ConnectBusDriver Fail : ");
            put_long(rc);
            console_puts("\n");
        }
        return -1;
    }
    u64 dma = m_dma_regs->m_ea;
    *patac_reg(dma, 16) = 0;
    *patac_reg(dma, 20) = 31;
    *patac_reg(dma, 24) = 31;
    volatile u32 *r = patac_reg(dma, 360);
    *r |= 0x400;
    (void)*r;
    r = patac_reg(dma, 368);
    *r |= 0x400;
    (void)*r;
    patac_eieio();
    init_controller();
    volatile iosys_mapped_region *c = m_ctrl_regs;
    u64 base = c->m_ea;
    volatile u32 *mode = patac_reg(base, 4080);
    u32 ready = *mode & 0x10000;
    if (ready != 0x10000) {
        for (long n = 65537; !(*mode & 0x10000); )
            if (--n == 0) {
                if (PATAC_DEBUG)
                    console_puts("<<<Error>>> Cannot release PATAC core reset\n");
                return -1;
            }
    }
    if (m_owner->m_sata)
        *patac_reg(base, 36) = 0x60008;
    else
        *patac_reg(base, 36) = 128;
    u64 b = c->m_ea;
    *patac_reg(b, 3840) = 1;
    *patac_reg(b, 0) = 0x130013;
    *patac_reg(b, 4) = 39;
    patac_eieio();
    set_udma_mode(0, 0);
    set_udma_mode(1, 0);
    patac_eieio();
    clear_patac_interrupt();
    if (PATAC_DEBUG)
        console_puts("InitializePATAC End.\n");
    return 0;
}
