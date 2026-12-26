#define CONSOLE_DEVICE_IMPL
#define PCI_DEVPARAM_MEMBERWISE_COPY
#include "console_devices.h"
#include "gbe_work.h"
#include "loader_param.h"

class dbgcard_bridge {
public:
    u64 poll();
    u32 read_config(u32 reg);
    void write_config(u32 reg, u32 v);
    void set_window(u8 n, u32 v);
    void write(u32 a, u32 v);
    u64 address(u32 a);
    u32 read(u32 a);
    void write2(u32 a, u32 v);
    u32 read2(u32 a);
};
dbgcard_bridge *get_dbgcard_bridge();

void copy_to_io(u64 dst, u64 src, u64 n);
void copy_from_io(u64 dst, u64 src, u64 n);

extern dbgcard_device *g_dbgcard_device;

static inline u64 mfmsr()
{
    u64 v;
    __asm__ volatile("mfmsr %0" : "=r"(v));
    return v;
}

static inline u64 ld_le64(const u64 *p)
{
    u64 t = *p, v;
    __asm__ volatile("ldbrx %0,0,%1" : "=r"(v) : "r"(&t), "m"(t));
    return v;
}

int dbgcard_device::v7()
{
    return 0;
}

int dbgcard_device::init()
{
    return 0;
}

int dbgcard_device::v6()
{
    return 0;
}

int dbgcard_device::irq()
{
    if (m_cp_bridge != 0)
        return 48;
    return m_devparam->dev == 7 ? 52 : 51;
}

u64 dbgcard_device::region_size()
{
    return m_cp_bridge != 0 ? 0x40000 : 0x100000;
}

u64 dbgcard_device::page_size()
{
    return 4096;
}

u64 dbgcard_device::window_size(u64 id)
{
    if (m_cp_bridge == 0)
        return 0;
    switch (id) {
    case 0:
    case 1:
        return 4096;
    case 2:
        return 0xE000;
    default:
        return 0;
    }
}

u64 dbgcard_device::window_address(u64 id)
{
    if (m_cp_bridge == 0)
        return 0;
    u64 a = m_cp_bridge->poll() - ioif1_address(loader_params()) + 0x10000;
    switch (id) {
    case 0:
        return a + 0x10000 - 8192;
    case 1:
        return a + 0x10000 - 4096;
    case 2:
        return a;
    default:
        return 0;
    }
}

u64 dbgcard_device::window_offset(u64 id)
{
    if (m_cp_bridge == 0)
        return 0;
    u64 a = m_cp_bridge->poll() - ioif1_address(loader_params());
    switch (id) {
    case 0:
        return a + 0x10000 - 8192;
    case 1:
        return a + 0x10000 - 4096;
    case 2:
        return a;
    default:
        return 0;
    }
}

u64 dbgcard_device::channel_bar1_address(u64 id)
{
    u64 a = m_bar1 + (id << 12);
    if (m_cp_bridge != 0)
        return m_cp_bridge->address(a);
    return a;
}

u64 dbgcard_device::channel_block_address(u64 id)
{
    u64 a = (u32)(m_bar0 + 0x2000000) + (id << 20);
    if (m_cp_bridge != 0)
        return m_cp_bridge->address(a);
    return a;
}

static inline bool bridged(const dbgcard_device *d)
{
    return d->m_cp_bridge != 0;
}

__attribute__((used)) inline u32 dbgcard_device::read_bar0(u32 off)
{
    if (bridged(this))
        return m_cp_bridge->read(off + m_bar0);
    return g_southbridges[0]->read32(off + m_bar0);
}

__attribute__((used)) inline void dbgcard_device::write_bar0(u32 off, u32 v)
{
    if (bridged(this))
        m_cp_bridge->write2(off + m_bar0, v);
    else
        g_southbridges[0]->write32(off + m_bar0, v);
}

__attribute__((used)) inline u32 dbgcard_device::read_bar1(u32 off)
{
    u64 reg = (u32)((m_channel << 12) + m_bar1 + off);
    if (m_cp_bridge != 0)
        return m_cp_bridge->read2(reg);
    return g_southbridges[0]->read32(reg);
}

__attribute__((used)) inline void dbgcard_device::write_bar1(u32 off, u32 v)
{
    u64 reg = (u32)((m_channel << 12) + m_bar1 + off);
    if (m_cp_bridge != 0)
        m_cp_bridge->write(reg, v);
    else
        g_southbridges[0]->write32(reg, v);
}

static inline void write_bar1_0(dbgcard_device *d, u32 off, u32 v)
{
    if (d->m_cp_bridge != 0)
        d->m_cp_bridge->write(d->m_bar1 + off, v);
    else
        g_southbridges[0]->write32(d->m_bar1 + off, v);
}

dbgcard_device::~dbgcard_device()
{
    if (m_devparam != 0)
        delete m_devparam;
}

void dbgcard_device::write_ch(u32 off, u32 v)
{
    u64 reg = (u32)(off + ((m_channel << 20) + m_bar0 + 0x2000000));
    if (m_cp_bridge != 0)
        m_cp_bridge->write2(reg, v);
    else
        g_southbridges[0]->write32(reg, v);
}

u64 dbgcard_device::window_size2(u64 id)
{
    if (m_cp_bridge == 0)
        return 0;
    switch (id) {
    case 0:
    case 1:
        return 4096;
    case 2:
        return 0xE000;
    default:
        return 0;
    }
}

int dbgcard_device::v5()
{
    write_bar0(8, 1);
    delay(100);
    return 0;
}

void dbgcard_device::irq_enable_188(u64 bit, int lock)
{
    if (lock != 0) {
        rw_spin_lock::writer_lock w(&m_lock);
        write_bar0(0x188, read_bar0(0x188) | (1UL << bit));
    } else {
        write_bar0(0x188, read_bar0(0x188) | (1UL << bit));
    }
}

void dbgcard_device::irq_disable_188(u64 bit, int lock)
{
    if (lock != 0) {
        rw_spin_lock::writer_lock w(&m_lock);
        write_bar0(0x188, read_bar0(0x188) & ~(1UL << bit));
    } else {
        write_bar0(0x188, read_bar0(0x188) & ~(1UL << bit));
    }
}

void dbgcard_device::tx_irq_enable(u64 bit, int lock)
{
    if (lock != 0) {
        rw_spin_lock::writer_lock w(&m_lock);
        write_bar0(0x190, read_bar0(0x190) | (1 << bit));
    } else {
        write_bar0(0x190, read_bar0(0x190) | (1 << bit));
    }
}

int dbgcard_device::send(const void *buf, u64 len, u16 *status)
{
    u64 msr = mfmsr();
    rw_spin_lock::writer_lock w(&m_lock);
    int rc;
    *status = 0;
    if (m_busy || (read_bar1(0x10) & 0xC0000000) != 0) {
        rc = -9;
    } else {
        if (m_cp_bridge != 0)
            copy_to_io(m_tx_buf + m_cp_bridge->poll(), (u64)buf, (u16)len);
        else
            memcpy_stub((void *)m_tx_buf, buf, (u16)len);
        __asm__ volatile("sync" ::: "memory");
        write_bar1(0x1C, (u16)len);
        write_bar0(0x1C0, 1UL << m_channel);
        if (msr & 0x8000) {
            m_busy = true;
            tx_irq_enable(m_channel, 0);
        } else {
            u64 bit;
            while ((read_bar0(0x18C) & (u32)(bit = 1UL << m_channel)) == 0)
                delay(10);
            write_bar0(0x18C, bit);
        }
        rc = 0;
        *status = len;
    }
    return rc;
}

void dbgcard_device::rx_irq_enable(u64 bit, int lock)
{
    if (lock != 0) {
        rw_spin_lock::writer_lock w(&m_lock);
        write_bar0(0x198, read_bar0(0x198) | (1 << bit));
    } else {
        write_bar0(0x198, read_bar0(0x198) | (1 << bit));
    }
}

void dbgcard_device::rx_irq_done(u64 bit, int lock)
{
    if (lock != 0) {
        rw_spin_lock::writer_lock w(&m_lock);
        write_bar0(0x198, read_bar0(0x198) & (u16)~(1 << bit));
        if (m_channel == bit)
            m_rx_ready = true;
    } else {
        write_bar0(0x198, read_bar0(0x198) & (u16)~(1 << bit));
        if (m_channel == bit)
            m_rx_ready = true;
    }
}

int dbgcard_device::receive(void *buf, u64 size, u16 *len)
{
    rw_spin_lock::writer_lock w(&m_lock);
    int rc = -10;
    *len = 0;
    if (m_rx_ready) {
        if (m_cp_bridge == 0) {
            g_southbridges[0]->write32(0xD814, m_status_buf);
            g_southbridges[0]->read32(0xD810);
        }
        write_bar0(0x194, 1UL << m_channel);
        u16 n;
        if (m_cp_bridge != 0) {
            u64 p = m_rx_buf + m_cp_bridge->poll();
            u64 le = ld_le64((const u64 *)p);
            n = size;
            if ((u16)size > (u16)le)
                n = le;
            copy_from_io((u64)buf, p, n);
        } else {
            unsigned char *p = (unsigned char *)m_rx_buf;
            n = (p[1] << 8) | p[0];
            if (n > (u16)size)
                n = size;
            memcpy_stub(buf, p, n);
        }
        __asm__ volatile("sync" ::: "memory");
        write_bar1(0, 0);
        write_bar0(0x1C4, 1UL << m_channel);
        *len = n;
        m_rx_ready = false;
        rx_irq_enable(m_channel, 0);
        rc = 0;
    }
    return rc;
}

void dbgcard_device::tx_irq_done(u64 bit, int lock)
{
    if (lock != 0) {
        rw_spin_lock::writer_lock w(&m_lock);
        write_bar0(0x190, read_bar0(0x190) & (u16)~(1 << bit));
        if (m_channel == bit) {
            write_bar0(0x18C, 1UL << m_channel);
            m_busy = false;
        }
    } else {
        write_bar0(0x190, read_bar0(0x190) & (u16)~(1 << bit));
        if (m_channel == bit) {
            write_bar0(0x18C, 1UL << m_channel);
            m_busy = false;
        }
    }
}

inline u32 dbgcard_device::cfg_read32(u32 reg)
{
    if (m_cp_bridge != 0)
        return m_cp_bridge->read_config(reg);
    return pci_config_read32(m_devparam, reg);
}

inline void dbgcard_device::cfg_write32(u32 reg, u32 v)
{
    if (m_cp_bridge != 0)
        m_cp_bridge->write_config(reg, v);
    else
        pci_config_write32(m_devparam, reg, v);
}

void dbgcard_device::setup()
{
    long bar = cfg_read32(16);
    m_bar0 = bar;
    if ((bar & 1) || (bar & 6))
        return;
    cfg_write32(16, 0xFFFFFFFF);
    u32 size = cfg_read32(16) & 0xFFFFFFF0;
    cfg_write32(16, m_bar0);
    m_bar0 &= 0xFFFFFFF0;
    m_bar0_size = -size;

    bar = cfg_read32(20);
    m_bar1 = bar;
    if ((bar & 1) || (bar & 6))
        return;
    cfg_write32(20, 0xFFFFFFFF);
    size = cfg_read32(20) & 0xFFFFFFF0;
    cfg_write32(20, m_bar1);
    m_bar1 &= 0xFFFFFFF0;
    m_bar1_size = -size;

    cfg_write32(4, 6);
    if (m_cp_bridge != 0)
        m_cp_bridge->set_window(2, 0);
    write_bar0(8, 0);
    delay(100);
    write_bar0(0x184, read_bar0(0x184));
    write_bar0(0x18C, read_bar0(0x18C));
    write_bar0(0x194, read_bar0(0x194));
    write_bar0(0x19C, read_bar0(0x19C));
    write_bar0(0x1A4, read_bar0(0x1A4));

    if (m_cp_bridge != 0) {
        m_rx_buf = 0x1E000;
        m_tx_buf = 0xE000;
    } else {
        m_rx_buf = get_gbe_work()->allocate(0x8000, 128);
        m_tx_buf = get_gbe_work()->allocate(0x8000, 128);
        u64 s = get_gbe_work()->allocate(4096, 128);
        gbe_work *w = get_gbe_work();
        m_status_buf = s - (u64)w->m_region + w->m_io + 0x80000000;
    }

    write_bar0(0x190, 0);
    write_bar0(0x188, 0);
    write_bar0(0x1A0, 0);
    if (m_channel == 0)
        write_bar0(0x198, 1);
    write_bar0(0x1A8, 0);
    write_bar1_0(this, 8, 0xFFFFFFFF);
    write_bar1_0(this, 0x14, 0xFFFFFFFF);
    write_bar1_0(this, 0x1C, 0);

    if (m_cp_bridge != 0) {
        write_bar1(8, m_rx_buf);
        write_bar1(0x14, m_tx_buf);
    } else {
        gbe_work *w = get_gbe_work();
        write_bar1(8, m_rx_buf - (u64)w->m_region + w->m_io + 0x80000000);
        w = get_gbe_work();
        write_bar1(0x14, m_tx_buf - (u64)w->m_region + w->m_io - 0x80000000);
    }
}

dbgcard_device::dbgcard_device(console_port *p, int a, pci_device *d, int bus, int b)
    : console_device(p, a, bus), m_bar0(0), m_bar0_size(0), m_bar1(0), m_bar1_size(0), m_tx_buf(0),
      m_rx_buf(0), m_status_buf(0), m_channel(b), m_devparam(0), m_cp_bridge(0), m_rx_ready(false)
{
    g_dbgcard_device = this;
    m_cp_bridge = get_dbgcard_bridge();
    if (m_cp_bridge == 0)
        m_devparam = new (std::nothrow) pci_devparam(*(pci_devparam *)d);
    setup();
}
