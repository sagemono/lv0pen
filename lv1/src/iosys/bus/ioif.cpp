#define VALID_IO_PAGE_SHIFT_BOOL
#define LOADER_PARAM_GET_BOOL
#include "iosys_sb_epcic.h"
#include "io_space.h"
#include "console.h"
#include "loader_param.h"
#include "heap.h"
#include "event_port.h"
#include "cellos_std.h"
#include "unit_static.h"

static ioif *g_ioif;

static const u64 SB_CHIP_ID = 0x8000024000087000UL;
static const u64 SB_CHIP_ID2 = 0x800002400008700CUL;

ioif *get_ioif()
{
    return g_ioif;
}

ioif::ioif()
    : m_initialized(false), m_sb_base(0), m_chip_word(~0U), m_chip_word2(0), m_bridge(0), m_core(0),
      m_176(0), m_184(0), m_large_pciex(false), m_468(0), m_pool(0), m_dthread_base(0)
{
    g_ioif = this;
    for (int i = 0; i < 16; i++)
        m_devices[i] = 0;
    for (int i = 0; i < 17; i++) {
        m_internal[i] = 0;
        m_external[i] = 0;
    }
}

u32 ioif::chip_id_word()
{
    return m_chip_word;
}

bool ioif::is_chip_type1()
{
    return (m_chip_byte[0] & 0x3F) == 1;
}

bool ioif::is_chip_type3()
{
    return (m_chip_byte[0] & 0x3F) == 3;
}

bool ioif::is_chip_type4()
{
    return (m_chip_byte[0] & 0x3F) == 4;
}

void ioif::close_all(u64 lpar)
{
    for (int i = 0; i < 16; i++)
        if (m_devices[i] != 0)
            m_devices[i]->close(lpar);
}

ioif_device *ioif::device(u32 slot)
{
    return m_devices[slot];
}

__attribute__((used)) inline u64 ioif::io_base(u32 kind)
{
    switch (kind) {
    case 2:
        return 0x100000000UL;
    case 4:
        return 0x600000000UL;
    case 7:
        return 0x680000000UL;
    case 8:
        return 0x400000000UL;
    case 9:
        return 0x500000000UL;
    case 10:
        return 0x200000000UL;
    case 11:
        return 0x300000000UL;
    case 12:
    case 14:
        return 0x700000000UL;
    default:
        return 0;
    }
}

int ioif::check_range(u64 addr, u64 size)
{
    int rc = 0;
    if (addr + size <= 0x80000000UL)
        return rc;
    return -17;
}

int ioif::check_address(u64 addr)
{
    int rc = 0;
    if (addr <= 0x7FFFFFFFUL)
        return rc;
    return -17;
}

u32 ioif::size_code(u64 size)
{
    return (30 - __builtin_clz((u32)size)) << 3;
}

__attribute__((used)) inline io_allocater *ioif::external_allocator(u32 slot)
{
    u32 kind = m_devices[slot]->m_kind;
    if (kind == 16)
        return 0;
    u32 k = kind == 12 || kind == 14 ? 16 : kind;
    if (m_external[k] == 0) {
        u64 scale = kind == 2 ? 0 : 128;
        u64 base = io_base(kind);
        u64 io = base + 0x40000000;
        u64 lpar1_base = base;
        u64 lpar1_size = 0x40000000;
        if (k != 16) {
            lpar1_base = base + 0x20000000;
            lpar1_size = 0x20000000;
        }
        m_external[k] = new (std::nothrow) external_io_allocater(io, 0x40000000,
                                                                  lpar1_base, lpar1_size, scale);
    }
    return m_external[k];
}

__attribute__((used)) inline io_allocater *ioif::internal_allocator(u32 slot)
{
    u32 kind = m_devices[slot]->m_kind;
    if (kind == 16)
        return 0;
    u32 k = kind == 12 || kind == 14 ? 16 : kind;
    if (m_internal[k] == 0) {
        u64 base = io_base(kind);
        u64 size = 0x40000000;
        if (k != 16) {
            base += 0x20000000;
            size = 0x20000000;
        }
        m_internal[k] = new (std::nothrow) internal_io_allocater(base, size);
    }
    return m_internal[k];
}

int ioif::v_22BD9C()
{
    return 0;
}

static inline u64 mmio_offset(ioif *io, u32 kind)
{
    if (kind == 14)
        return 0;
    if (kind == 6)
        return io->m_dthread_base;
    return 0;
}

int ioif::map_mmio(u32 slot, u64 addr, u64 c, u64 d, u64 *out)
{
    if (addr <= 0xFFFFFFFUL) {
        *out = addr + m_sb_base;
        return 0;
    }
    *out = 0;
    *out = addr + 0x24000000000UL + mmio_offset(this, slot);
    return 0;
}

int ioif::real_address(u32 slot, u64 addr, u64 *out)
{
    *out = addr + 0x24000000000UL + mmio_offset(this, slot);
    return 0;
}

class sb_epcic_driver;
sb_epcic_driver *get_sb_epcic_driver();
int sb_epcic_driver_stop(sb_epcic_driver *d);
int sb_epcic_driver_clear(sb_epcic_driver *d);

void ioif::set_power(u32 flags)
{
    sb_epcic_driver *e = get_sb_epcic_driver();
    if (e != 0) {
        sb_epcic_driver_stop(e);
        sb_epcic_driver_clear(e);
    }
    for (int i = 0; i < 16; i++) {
        ioif_device *d = m_devices[i];
        if (d == 0)
            continue;
        bool on;
        if ((i == 3 || i == 4) && (flags & 0x800))
            on = true;
        else if (i == 0)
            on = (flags & 0x400) != 0;
        else if (i == 6)
            on = (flags & 0x1000) != 0;
        else
            on = false;
        d->enable(on);
    }
}

ioif::~ioif()
{
    if (m_initialized) {
        m_sb_base = 0;
        for (int i = 0; i < 16; i++)
            if (m_devices[i] != 0) {
                delete m_devices[i];
                m_devices[i] = 0;
            }
        if (m_bridge != 0)
            delete m_bridge;
        if (m_core != 0)
            delete m_core;
        if (m_176 != 0)
            delete m_176;
        if (m_184 != 0)
            m_184->release();
        for (int i = 0; i < 17; i++) {
            if (m_internal[i] != 0)
                delete m_internal[i];
            if (m_external[i] != 0)
                delete m_external[i];
        }
    }
}

void *allocate_pages_int(stockpile *pool, int order)
    __asm__("_Z14allocate_pagesP9stockpilej");

static inline int ioif_cntlzd(u64 v)
{
    u64 n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(v));
    return n;
}

static inline int dma_order(u64 n, u64 size)
{
    if (n != 0) {
        u64 top = n & (1UL << (63 - ioif_cntlzd(n)));
        if (top != n || n > 0x100000000UL) {
            n = top;
            if (size > top)
                n = top * 2;
        }
    }
    return 63 - ioif_cntlzd(n);
}

int ioif::unmap_dma(u32 slot, u64 handle, u64 size, u64 shift, u64 real, u64 ioid, int keep)
{
    ioif_device *d = m_devices[slot];
    u64 io;
    if (d == 0 || slot > 15 || d->translate(handle, &io) != 0)
        return -17;
    u64 page = d->page_bytes(shift);
    u64 end = real + size;
    u64 at = io;
    for (u64 a = real; a < end; a += page, at += page) {
        u64 st = put_iopte_real(0, at, a, ioid, 0x2000000000000000UL);
        if (st != 0) {
            if ((int)st < 0)
                return st;
            break;
        }
    }
    if (keep != 0)
        return 0;
    int order = dma_order(page < size ? size : page, size);
    free_pages(m_pool, real, order);
    return 0;
}

int ioif::map_dma(u32 slot, u64 handle, u64 size, u64 shift, u64 flags, u64 *real, u64 ioid)
{
    ioif_device *d = m_devices[slot];
    if (d == 0 || slot > 15)
        return -17;
    u64 io;
    int rc = d->translate(handle, &io);
    if (rc != 0)
        return -17;
    u64 page = d->page_bytes(shift);
    u64 base = *real;
    if (base == 0) {
        if (m_pool == 0)
            m_pool = t_page_pool;
        base = (u64)allocate_pages_int(m_pool, dma_order(page < size ? size : page, size));
        if (base == 0)
            return -2;
        *real = base;
    }
    u64 end = base + size;
    u64 at = io;
    for (u64 a = base; a < end; a += page, at += page) {
        u64 r = put_iopte_real(0, at, a, ioid, flags);
        if (r != 0)
            return r;
    }
    return rc;
}

static inline bool chip_type4(u32 id)
{
    return (id >> 24 & 0x3F) == 4;
}

int ioif::init()
{
    if (m_initialized)
        return 0;
    m_sb_base = 0x24000000000UL;
    u32 id = *(volatile u32 *)SB_CHIP_ID;
    m_chip_word = id;
    if (chip_type4(id))
        m_chip_word2 = *(volatile u32 *)SB_CHIP_ID2;
    loader_param_table *t = loader_params();
    u64 large;
    if (loader_param_get(t, "sys.lv1.large_pciex", &large) && large == 1) {
        m_large_pciex = true;
        console_puts("PCI Express use 1GB MMIO area.(sys.lv1.large_pciex is 1.)\n");
        console_puts(" DDR    : 0x2000_0000 - 0x2FFF_FFFF  256MB\n");
        console_puts(" PCI    : 0x3000_0000 - 0x3FFF_FFFF  256MB\n");
        console_puts(" PCI Ex : 0x4000_0000 - 0x7FFF_FFFF  1GB\n");
    }
    u64 thread;
    if (loader_param_get(t, "sys.lv1.iosys.pci.d.thread", &thread)) {
        if (thread == 1)
            m_dthread_base = 0x80000000UL;
        else if (thread == 2)
            m_dthread_base = 0x100000000UL;
        else if (thread == 3)
            m_dthread_base = 0x180000000UL;
        if (thread != 0) {
            console_puts("sys.lv1.iosys.pci.d.thread is ");
            g_console.set_base(10);
            put_long(thread);
            console_puts("\n");
        }
    }
    setup_devices();
    for (int i = 0; i < 16; i++)
        if (m_devices[i] != 0)
            external_allocator(i);
    setup_irqs();
    create_sdmac();
    create_error_handler();
    m_initialized = true;
    return 0;
}

static inline io_allocater *allocator_for(ioif *io, u32 slot, u64 *lpar)
{
    class lpar *p = t_partition;
    *lpar = 0;
    if (p != 0)
        *lpar = p->m_entry.m_id;
    if (*lpar == 0)
        return io->internal_allocator(slot);
    return io->external_allocator(slot);
}

int ioif::release_io(u32 slot, u64 io)
{
    u64 lpar;
    io_allocater *a = allocator_for(this, slot, &lpar);
    if (a == 0)
        return -6;
    return a->release(lpar, io);
}

int ioif::release_handle(u32 slot, u64 handle)
{
    u64 io;
    int rc = -17;
    if (slot <= 15 && m_devices[slot]->translate(handle, &io) == 0) {
        rc = release_io(slot, io);
        if (rc > 0)
            rc = 0;
    }
    return rc;
}

int ioif::allocate_io(u32 slot, u64 size, u64 shift, u64 *out)
{
    if (!valid_io_page_shift(shift))
        return -17;
    u64 lpar;
    io_allocater *a = allocator_for(this, slot, &lpar);
    if (a == 0)
        return -2;
    u64 io = 0;
    int rc = a->allocate(lpar, size, shift, &io);
    if (rc == 0)
        *out = io;
    return rc;
}

static inline int slot_bus_address(ioif *io, u32 slot, u64 addr, u64 *out)
{
    if (slot > 15)
        return -17;
    return io->m_devices[slot]->bus_address(addr, out);
}

int ioif::map_io(u32 slot, u64 size, u64 *bus, u64 shift)
{
    ioif_device *d = m_devices[slot];
    if (d == 0)
        goto bad;
    u64 n = size;
    if (size != 0) {
        u64 top = size & (1UL << (63 - ioif_cntlzd(size)));
        if (top != size || size > 0x100000000UL) {
            if (size > top) {
                n = top * 2;
                if (n > 0x100000000UL)
                    goto bad;
            } else {
                n = top;
                if (n > 0x100000000UL)
                    goto bad;
            }
        }
    }
    u64 io;
    int rc = allocate_io(slot, n, shift, &io);
    if (rc != 0)
        return rc;
    rc = slot_bus_address(this, slot, io, bus);
    if (rc == 0)
        return rc;
    if (d->m_dma.m_head == 0 && slot != 6) {
        console_puts("######## update io base segment. io addr : 0x");
        g_console.set_base(16);
        put_long(io);
        console_puts("\n");
        if (slot > 15)
            rc = -17;
        else {
            m_devices[slot]->set_window(io);
            rc = slot_bus_address(this, slot, io, bus);
            if (rc == 0)
                return rc;
        }
        release_io(slot, io);
        return rc;
    }
    rc = -9;
    release_io(slot, io);
    return rc;
bad:
    return -17;
}
