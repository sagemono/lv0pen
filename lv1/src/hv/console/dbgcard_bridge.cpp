#include "iosys_sb_epcic.h"
#include "cellos_std.h"

void sb_core_set_window(sb_core *core, u8 index, u32 v) __asm__("_ZN7sb_core10set_windowEjj");

class dbgcard_bridge {
public:
    sb_core *m_dev;
    u64 m8;
    sb_reg_block *m_ctl;
    sb_reg_block *m_cfg;
    u64 m20;
    u32 m_window[4];

    dbgcard_bridge(sb_core *d, sb_reg_block *ctl, sb_reg_block *cfg)
        : m_dev(d), m8(0), m_ctl(ctl), m_cfg(cfg), m20(0)
    {
        m_window[0] = 0;
        m_window[3] = 0;
        m_window[1] = 0;
        m_window[2] = 0;
    }
    static u32 local(u32 a) { return ((a >> 2) & 0x1FC0000) | (a & 0x3FFFF); }

    u64 poll();
    u32 read_config(u32 reg);
    void write_config(u32 reg, u32 v);
    void set_window(u8 n, u32 v);
    void write(u32 a, u32 v);
    u64 address(u32 a);
    u32 read(u32 a);
    void write2(u32 a, u32 v);
    u32 read2(u32 a);
    bool init();
};

u64 dbgcard_bridge::poll()
{
    return m_ctl->address();
}

u32 dbgcard_bridge::read_config(u32 reg)
{
    return m_cfg->read32(reg + 0x20000);
}

void dbgcard_bridge::write_config(u32 reg, u32 v)
{
    m_cfg->write32(reg + 0x20000, v);
}

void dbgcard_bridge::set_window(u8 n, u32 v)
{
    if (m_window[n] != v) {
        sb_core_set_window(m_dev, n, v);
        m_window[n] = v;
    }
}

void dbgcard_bridge::write(u32 a, u32 v)
{
    m_cfg->write32(local(a), v);
}

u64 dbgcard_bridge::address(u32 a)
{
    return m_cfg->io_address() + local(a);
}

u32 dbgcard_bridge::read(u32 a)
{
    return m_cfg->read32(local(a));
}

void dbgcard_bridge::write2(u32 a, u32 v)
{
    m_cfg->write32(local(a), v);
}

u32 dbgcard_bridge::read2(u32 a)
{
    return m_cfg->read32(local(a));
}

bool dbgcard_bridge::init()
{
    set_window(1, 0x2000000);
    m_ctl->write16(0, 1);
    iosys_delay(1);
    set_window(2, 0x2000000);
    u32 id = m_cfg->read32(0x80000);
    if (id != 0x104D && id != 0x905D104D)
        return false;
    if ((u16)m_cfg->read32(0x20000) != 0x104D)
        return false;
    if (m_cfg->read32(0x20000) >> 16 != 0x81FF)
        return false;
    set_window(0, 0);
    m_cfg->write32(0x80010, 0);
    m_cfg->write32(0x80014, 0x10000);
    m_cfg->write32(0x80004, m_cfg->read32(0x80004) | 0x940);
    m_cfg->write32(0x20010, 0x4000000);
    m_cfg->write32(0x20014, 0x20000);
    m_cfg->write32(0x2000C, m_cfg->read32(0x2000C) | 0x4000);
    return true;
}

static bool s_dbgcard_bridge_present = true;
static dbgcard_bridge *s_dbgcard_bridge;

dbgcard_bridge *get_dbgcard_bridge()
{
    if (!s_dbgcard_bridge_present)
        return 0;
    if (s_dbgcard_bridge != 0)
        return s_dbgcard_bridge;
    ioif *p = get_ioif();
    if (p == 0) {
        s_dbgcard_bridge_present = false;
        return 0;
    }
    if (!p->is_chip_type4() && !p->is_chip_type3()) {
        s_dbgcard_bridge_present = false;
        return 0;
    }
    sb_core *d = p->m_core;
    if (d == 0 || d->m_blocks[1] == 0 || d->m_blocks[2] == 0) {
        s_dbgcard_bridge_present = false;
        return 0;
    }
    s_dbgcard_bridge = new (std::nothrow) dbgcard_bridge(d, d->m_blocks[1], d->m_blocks[2]);
    if (!s_dbgcard_bridge->init()) {
        delete s_dbgcard_bridge;
        s_dbgcard_bridge_present = false;
        return 0;
    }
    return s_dbgcard_bridge;
}
