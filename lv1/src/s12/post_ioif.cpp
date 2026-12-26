#include "iosys_ioif.h"
#include "iosys_sb_epcic.h"
#include "cellos_std.h"
#include "console.h"
#include "loader_param.h"

class sb_error_handler {
public:
    sb_error_handler(ioif *io, int level);
    virtual ~sb_error_handler();
    int request_irqs();
private:
    char m_state[0x50];
};

static inline u32 chip_type(const ioif *io)
{
    return io->m_chip_byte[0] & 0x3F;
}

static inline u32 cntlzw(u32 v)
{
    u32 n;
    __asm__("cntlzw %0,%1" : "=r"(n) : "r"(v));
    return n;
}

static inline volatile u32 &sb_reg(u64 base, u64 off)
{
    return *(volatile u32 *)((base + off) | 0x8000000000000000UL);
}

ioif_device *ioif::create_device(u32 slot, u64 base, u32 kind)
{
    ioif_device *dev = new (std::nothrow) ioif_device(slot, base, kind, this);
    if (dev != 0) {
        if (slot == 6 || slot == 13)
            return dev;
        u64 segment;
        switch (kind) {
        case 2:
            segment = 1UL << 32;
            break;
        case 4:
            segment = 6UL << 32;
            break;
        case 7:
            segment = (6UL << 32) | 0x80000000UL;
            break;
        case 8:
            segment = 4UL << 32;
            break;
        case 9:
            segment = 5UL << 32;
            break;
        case 10:
            segment = 2UL << 32;
            break;
        case 11:
            segment = 3UL << 32;
            break;
        case 12:
        case 14:
            segment = 7UL << 32;
            break;
        default:
            segment = 0;
            break;
        }
        int rc = dev->set_window(segment);
        if (rc != 0) {
            console_puts("sb_device set_iosegment error:0x");
            g_console.set_base(16);
            put_long(rc);
            console_puts("\n");
            console_puts("  controller id:");
            g_console.set_base(10);
            put_long(slot);
            console_puts("\n");
            delete dev;
            dev = 0;
        }
    }
    return dev;
}

void ioif::setup_devices()
{
    ioif_device *dev;

    dev = m_devices[0] = create_device(0, 2, 2);
    dev->add_region(0, 0x2800, 0x200);
    dev->add_region(1, 0x3004000, 0x1000);

    dev = m_devices[1] = create_device(1, 4, 10);
    dev->add_region(0, 0x2000, 0x200);
    dev->add_region(1, 0x3000000, 0x1000);
    dev->add_region(2, 0x3800000, 0x1000);
    if (chip_type(this) == 3 || chip_type(this) == 4)
        dev->add_region(3, 0x3802000, 0x1000);

    dev = m_devices[2] = create_device(2, 4, 11);
    dev->add_region(0, 0x2200, 0x200);
    dev->add_region(1, 0x3001000, 0x1000);
    dev->add_region(2, 0x3801000, 0x1000);
    if (chip_type(this) == 3 || chip_type(this) == 4)
        dev->add_region(3, 0x3803000, 0x1000);

    dev = m_devices[3] = create_device(3, 3, 8);
    dev->add_region(0, 0x2400, 0x200);
    dev->add_region(1, 0x3010000, 0x10000);
    dev->add_region(2, 0x3810000, 0x10000);

    dev = m_devices[4] = create_device(4, 3, 9);
    dev->add_region(0, 0x2600, 0x200);
    dev->add_region(1, 0x3020000, 0x10000);
    dev->add_region(2, 0x3820000, 0x10000);

    if (((m_chip_word >> 24) & 0x3F) == 1) {
        dev = m_devices[5] = create_device(5, 3, 4);
        dev->add_region(0, 0x1600, 0x200);
        dev->add_region(1, 0xE000, 0x1000);
        if (!m_large_pciex)
            dev->add_region(2, 0x40000000, 0x20000000);
        else
            dev->add_region(2, 0x40000000, 0x40000000);
    }
    if (((m_chip_word >> 24) & 0x3F) != 4) {
        dev = m_devices[6] = create_device(6, 3, 0);
        dev->add_region(0, 0x1800, 0x200);
        dev->add_region(1, 0xD000, 0x1000);
        if (!m_large_pciex)
            dev->add_region(2, 0x60000000, 0x20000000);
        else
            dev->add_region(2, 0x30000000, 0x10000000);
    }

    dev = m_devices[7] = create_device(7, 3, 12);
    dev->add_region(0, 0x2C00, 0x200);
    dev->add_region(1, 0x3005000, 0x1000);
    dev->add_region(2, 0x3006000, 0x1000);

    if (chip_type(this) == 1) {
        dev = m_devices[10] = create_device(10, 4, 14);
        dev->add_region(0, 0x1C00, 0x400);
        dev->add_region(1, 0x1C000000, 0x4000000);
        dev->add_region(2, 0xF00000, 0x100000);
        dev->add_region(3, 0x1000000, 0x1000);

        dev = m_devices[13] = create_device(13, 1, 16);
        dev->add_region(3, 0x1000000, 0x1000);
    } else {
        dev = m_devices[12] = create_device(12, 3, 14);
        dev->add_region(0, 0x1C00, 0x200);
        dev->add_region(1, 0xFFF000, 0x1000);
        dev->add_region(2, 0x1C000000, 0x4000000);
    }

    m_devices[9] = create_device(9, 0, 14);

    if (chip_type(this) == 1) {
        dev = m_devices[11] = create_device(11, 2, 7);
        dev->add_region(0, 0x800, 0x200);
        dev->add_region(1, 0x10000000, 0x100000);
    }
}

static inline void set_window_ctl(u64 base, u64 off, u32 v)
{
    sb_reg(base, off) = (sb_reg(base, off) & 0xFFF) | v;
}

void ioif::setup_bus_registers()
{
    u64 base;
    bool sb_old = chip_type(this) == 1;
    if (!sb_old)
        sb_old = chip_type(this) == 2;
    if (sb_old) {
        base = m_sb_base;
        sb_reg(base, 0x87020) |= 4;
        sb_reg(base, 0x87030) |= 4;
        sb_reg(base, 0x3168) = (sb_reg(base, 0x3168) & 0xE07) | 0x30004B0;
        sb_reg(base, 0x3160) = (sb_reg(base, 0x3160) & 0xE07) | 0x38004B0;
        sb_reg(base, 0x2F70) |= 0x400;
        sb_reg(base, 0x2F68) = 0x100004D8;
    } else {
        base = m_sb_base;
    }
    set_window_ctl(base, 0x2170, 0x3000400);
    set_window_ctl(base, 0x2168, 0x3800400);
    bool type3 = chip_type(this) == 3;
    bool is3 = type3;
    if (is3 || chip_type(this) == 4)
        set_window_ctl(base, 0x2160, 0x3802400);
    set_window_ctl(base, 0x2370, 0x3001400);
    set_window_ctl(base, 0x2368, 0x3801400);
    bool sb_new = chip_type(this) == 3;
    if (!sb_new)
        sb_new = chip_type(this) == 4;
    if (sb_new)
        set_window_ctl(base, 0x2360, 0x3803400);
    set_window_ctl(base, 0x2570, 0x3010400);
    set_window_ctl(base, 0x2568, 0x3810400);
    set_window_ctl(base, 0x2770, 0x3020400);
    set_window_ctl(base, 0x2768, 0x3820400);
    set_window_ctl(base, 0x2970, 0x3004400);
    set_window_ctl(base, 0x2D70, 0x3005400);
    set_window_ctl(base, 0x2D68, 0x3006400);
}

static inline void enable_bus_errors_(ioif *io)
{
    if (chip_type(io) != 1)
        return;
    u64 base = io->m_sb_base;
    u32 window = ((30 - cntlzw(0x100000)) << 3) | 0x10000400;
    sb_reg(base, 0x87020) |= 2;
    sb_reg(base, 0x87030) |= 2;
    if ((sb_reg(base, 0x3568) & 0x400) == 0)
        sb_reg(base, 0x3568) = window;
    sb_reg(base, 0x970) |= 0x400;
}

void ioif::enable_bus_errors()
{
    enable_bus_errors_(this);
}

void ioif::setup_irqs()
{
    setup_bus_registers();
    create_gbus_driver();
    create_ebus_driver();
    enable_bus_errors_(this);

    u64 base = m_sb_base;
    sb_reg(base, 0x2D88) = (sb_reg(base, 0x2D88) & ~0x300) | 0x100;
    sb_reg(base, 0x2988) = sb_reg(base, 0x2988) & ~0x300;
    if (chip_type(this) == 3) {
        sb_reg(base, 0x2088) = (sb_reg(base, 0x21A8) >> 16) & 0xFF;
        sb_reg(base, 0x2288) = (sb_reg(base, 0x23A8) >> 16) & 0xFF;
    } else if (chip_type(this) == 4) {
        sb_reg(base, 0x2088) = 162;
        sb_reg(base, 0x2288) = 179;
    }
    sb_reg(base, 0x80250) |= 1;

    for (int i = 0; i < 16; i++)
        if (m_devices[i] != 0)
            m_devices[i]->clear_error();
}

void ioif::create_gbus_driver()
{
    m_bridge = 0;
    sb_bridge *bridge = new (std::nothrow) sb_bridge((u64)this);
    m_bridge = bridge;
    if (bridge == 0) {
        console_puts("can't create gbus driver\n");
        return;
    }
    if (bridge->initialize() != 0) {
        delete m_bridge;
        m_bridge = 0;
    }
}

void ioif::create_ebus_driver()
{
    m_core = 0;
    sb_core *core = new (std::nothrow) sb_core((u64)this);
    m_core = core;
    if (core == 0) {
        console_puts("can't create ebus driver\n");
        return;
    }
    if (core->initialize() != 0) {
        delete m_core;
        m_core = 0;
    }
}

void ioif::create_sdmac()
{
    if (chip_type(this) != 1)
        return;
    sdmac *dma = new (std::nothrow) sdmac(this, m_devices[11]);
    m_176 = (ioif_component *)dma;
    int rc = dma->init();
    if (rc != 0) {
        console_puts("SB DMA Controller initialization error:");
        put_long(rc);
        console_puts("\n");
        delete m_176;
        m_176 = 0;
    }
}

void ioif::create_error_handler()
{
    u64 level;
    if ((unsigned char)loader_param_get(loader_params(), "sys.lv1.iosys.errorhandler", &level)) {
        m_468 = level;
        if (m_468 != 1) {
            console_puts("sb error handler level is changed.(sys.lv1.iosys.errorhandler is ");
            put_long(level);
            console_puts(")\n");
        }
    }
    sb_error_handler *handler = new (std::nothrow) sb_error_handler(this, m_468);
    m_184 = (ioif_extension *)handler;
    handler->request_irqs();
}
