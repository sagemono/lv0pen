#define PATAC_DRIVER_UNIT
#include "iosys_patac.h"
#include "unit_counter.h"

static second_unit s_second_unit;

u64 check_access(u64 lpar, u64 kind, u64 what, u64 how);

static inline u16 id_word(u16 w)
{
    return (u16)((w >> 8) | (w << 8));
}

static inline void id_string(char *out, char *tmp, const u16 *w, int words)
{
    memset_stub(tmp, 0, 84);
    for (int i = 0; i < words; i++) {
        char lo = (char)w[i];
        out[2 * i] = lo;
        tmp[2 * i] = lo;
        char hi = (char)(w[i] >> 8);
        tmp[2 * i + 1] = hi;
        out[2 * i + 1] = hi;
    }
}

static inline void id_string(char *tmp, const u16 *w, int words)
{
    memset_stub(tmp, 0, 84);
    for (int i = 0; i < words; i++) {
        tmp[2 * i] = (char)w[i];
        tmp[2 * i + 1] = (char)(w[i] >> 8);
    }
}

long hdd_device::v43()
{
    return 0;
}

u64 hdd_device::get_type()
{
    return 0;
}

iosys_device *hdd_device::get_bus_device()
{
    return (iosys_device *)m_port->m_patac->m_dev;
}

bool hdd_device::has_regions()
{
    return !m_no_regions;
}

void hdd_context::on_done(void *arg, int status)
{
    volatile hdd_context *c = (hdd_context *)arg;
    c->m_done = 1;
    (void)c->m_done;
    patac_lwsync();
}

int hdd_device::v44()
{
    m_n_sectors = 0;
    return 0;
}

hdd_device::~hdd_device()
{
    m_n_sectors = 0;
}

hdd_device::hdd_device(storage_manager *m, u64 a, pata_port *port, storage_device *owner,
                       u64 drive, bool no_regions)
    : storage_dma_device(m, a, owner->get_bus_device()), m_port(port), m_drive(drive)
{
    m_ctx.m_hdd = this;
    m_no_regions = no_regions;
    m_ctx.m_port = port;
    m_lock = &port->m_device_lock;
    m_ctx.m_state = 0;
    m_ctx.m_aborted_tag = 0;
    m_ctx.m_aborted = 0;
    m_ctx.m_timer_armed = 0;
    m_ctx.m_retry_armed = 0;
    m_ctx.m_write_cache = 0;
    for (u32 i = 0; i < 16; i++)
        m_ctx.m_requests[i].m_state = 1;
    m_ctx.m_head = 0;
    m_lba48 = 0;
    m_sata = 0;
}

u64 hdd_device::get_port()
{
    bool on = m_manager->m_flash_ext_b == 1;
    bool flash_port = on;
    if (flash_port && m_port->m_index == 1 && m_drive == 0)
        return 16;
    return (u64)m_port->m_index * 2 + m_drive;
}

int hdd_device::confirm_request(u64 tag)
{
    u64 aborted_tag;
    u8 aborted;
    {
        spin_lock::guard g(m_lock);
        aborted_tag = m_ctx.m_aborted_tag;
        aborted = m_ctx.m_aborted;
    }
    if (!aborted || aborted_tag != tag)
        return -6;
    for (;;) {
        u64 t;
        {
            spin_lock::guard g(m_lock);
            t = m_ctx.m_aborted_tag;
            aborted = m_ctx.m_aborted;
        }
        if (!aborted || aborted_tag != t)
            return 0;
        patac_udelay(m_ctx.m_tb_clk, 16000);
    }
}

int hdd_device::abort_request(u64 tag)
{
    long rc = -6;
    spin_lock::guard g(m_lock);
    if (m_ctx.m_requests[m_ctx.m_head].m_state != 1) {
        int found = 0;
        u32 at = 0;
        u32 last = 0;
        u32 i = m_ctx.m_head;
        for (int n = 16; n != 0; n--) {
            if (m_ctx.m_requests[i].m_state == 1)
                break;
            last = i;
            if (m_ctx.m_requests[i].m_tag == tag) {
                if (m_ctx.m_requests[i].m_state == 0) {
                    at = i;
                    found = 1;
                } else if (m_ctx.m_requests[i].m_state == 2) {
                    m_ctx.m_aborted_tag = tag;
                    m_ctx.m_aborted = 1;
                    return -9;
                }
            }
            if (++i > 15)
                i = 0;
        }
        int hit = found;
        if (hit) {
            memset_stub(&m_ctx.m_requests[at], 0, sizeof(hdd_request));
            m_ctx.m_requests[at].m_state = last == at ? 1 : 3;
            rc = 0;
        }
    }
    return rc;
}

void hdd_device::v27()
{
    m_ctx.m_done = 0;
    int rc;
    if (m_lba48)
        rc = m_port->flush_cache_ext(m_drive, hdd_context::on_done, &m_ctx);
    else
        rc = m_port->flush_cache(m_drive, hdd_context::on_done, &m_ctx);
    if (rc == 0)
        wait_done();
    m_ctx.m_done = 0;
    if (m_port->smart_save_attributes(m_drive, hdd_context::on_done, &m_ctx) == 0)
        wait_done();
    m_ctx.m_done = 0;
    if (m_port->standby_immediate(m_drive, hdd_context::on_done, &m_ctx) == 0) {
        wait_done();
        m_port->stop(m_drive);
    }
}

int hdd_device::start(u64 tag, ata_callback cb, void *arg)
{
    m_ctx.m_tag = tag;
    m_ctx.m_callback = cb;
    m_ctx.m_callback_arg = arg;
    m_ctx.m_timer_ptr = &m_ctx.m_timer;
    m_ctx.m_retry_ptr = &m_ctx.m_retry;
    u64 clk;
    if ((u8)loader_param_get(loader_params(), "be.0.tb_clk", &clk))
        m_ctx.m_tb_clk = clk / 1000000;
    else
        m_ctx.m_tb_clk = 16;
    spin_lock::guard g(m_lock);
    begin_bring_up();
    return 0;
}

void hdd_device::issue_rw(u64 start, u32 count, u64 addr, u32 flags, u64 tag, u64 lpar, u64 real)
{
    if (flags & 4UL)
        flags = (flags & ~4u) | 0x40000000;
    m_ctx.m_start = start;
    m_ctx.m_count = count;
    m_ctx.m_addr = addr;
    m_ctx.m_flags = flags;
    m_ctx.m_lpar = lpar;
    m_ctx.m_real = real;
    m_ctx.m_tag = tag;
    m_ctx.m_state = 0;
    int rc;
    if ((flags & 8) && ((flags & 0x10UL) ? m_ctx.m_write_cache == 0 : m_ctx.m_write_cache != 0)) {
        rc = m_port->set_write_cache(m_drive, (flags & 0x10UL) == 0, hdd_context::on_write_cache_set,
                                     &m_ctx);
        if (rc == 0)
            return;
    }
    if (flags & 0x20UL)
        rc = m_port->verify(m_drive, start, count, 512, addr, lpar, flags, hdd_context::on_rw_done,
                            &m_ctx);
    else if (m_lba48)
        rc = m_port->read_write_ext(m_drive, start, count, 512, addr, lpar, flags,
                                    hdd_context::on_rw_done, &m_ctx);
    else
        rc = m_port->read_write(m_drive, start, count, 512, addr, lpar, flags,
                                hdd_context::on_rw_done, &m_ctx);
    if (rc == 0)
        return;
    m_ctx.complete(this, tag, rc);
    m_ctx.start_next(this);
}

long hdd_device::start_rw(u64 lpar, u64 start, u32 count, u64 addr, u32 flags, u64 *tag)
{
    if (addr == 0 || m_n_sectors < count + start)
        return -17;
    if (count == 0) {
        on_complete(*tag, 0);
        return 0;
    }
    int rc;
    spin_lock::guard g(m_lock);
    u64 real = 0;
    if (__builtin_expect(translate_current(addr, count << 9, &real) != 0, 0))
        real = addr & -(lpar == 0);
    pata_port *p = m_port;
    patac_lwsync();
    int idle = p->m_idle;
    if (m_ctx.m_requests[m_ctx.m_head].m_state == 1 && idle == 1) {
        u64 t = *tag;
        m_ctx.m_requests[m_ctx.m_head].m_state = 2;
        m_ctx.m_requests[m_ctx.m_head].m_tag = t;
        issue_rw(start, count, addr, flags, *tag, lpar, real);
        rc = 0;
    } else {
        bool held;
        if (m_ctx.m_requests[m_ctx.m_head].m_state != 1 || idle == 1) {
            held = false;
        } else {
            held = true;
            m_ctx.m_requests[m_ctx.m_head].m_state = 4;
        }
        u32 i = m_ctx.m_head;
        int n = 16;
        u32 at;
        for (;;) {
            at = i++;
            if (m_ctx.m_requests[at].m_state == 1)
                break;
            if (i > 15)
                i = 0;
            if (--n == 0) {
                rc = -9;
                if (held)
                    m_ctx.m_requests[m_ctx.m_head].m_state = 1;
                return rc;
            }
        }
        m_ctx.m_requests[at].m_state = 0;
        m_ctx.m_requests[at].m_kind = 1;
        m_ctx.m_requests[at].rw.start = start;
        m_ctx.m_requests[at].rw.count = count;
        m_ctx.m_requests[at].rw.addr = addr;
        m_ctx.m_requests[at].rw.flags = flags;
        m_ctx.m_requests[at].rw.real = real;
        m_ctx.m_requests[at].m_tag = *tag;
        m_ctx.m_requests[at].m_lpar = lpar;
        if (held && !m_ctx.m_timer_armed)
            m_ctx.arm_timer();
        rc = 0;
    }
    return rc;
}

void hdd_device::issue_command(u32 cmd, u64 cmd_addr, u32 cmd_size, u64 cmd_real, u64 data_addr,
                               u32 data_size, u64 data_real, u64 tag, u64 lpar)
{
    m_ctx.m_tag = tag;
    m_ctx.m_state = 0;
    m_ctx.m_lpar = lpar;
    int rc = 0x2050000;
    switch (cmd) {
    case 2:
        if (cmd_size > 31) {
            *(hdd_ata_command_bytes *)&m_ctx.m_command = *(hdd_ata_command_bytes *)cmd_real;
            if ((m_ctx.m_command.m_direction == 1 || m_ctx.m_command.m_direction == 2)
                && data_size != 0 && data_real == 0)
                break;
            rc = m_port->taskfile(m_drive, data_addr, lpar, &m_ctx.m_command,
                                  hdd_context::on_command_done, &m_ctx);
        }
        break;
    case 16:
        if (data_size > 7 && data_real != 0) {
            ((u32 *)data_real)[0] = m_n_sectors;
            ((u32 *)data_real)[1] = 512;
            m_ctx.complete(this, m_ctx.m_tag, 0);
            m_ctx.start_next(this);
            return;
        }
        break;
    case 27:
        if (cmd_size > 3)
            rc = m_port->set_transfer_mode(m_drive, *(u32 *)cmd_real, m_sata,
                                           hdd_context::on_command_done, &m_ctx);
        break;
    case 28:
        if (cmd_size > 3) {
            m_ctx.m_pio_mode = *(u32 *)cmd_real;
            rc = m_port->set_pio_mode(m_drive, *(u32 *)cmd_real, hdd_context::on_pio_mode_set,
                                      &m_ctx);
        }
        break;
    case 33:
        if (cmd_size > 3) {
            rc = m_port->set_reset(m_drive, *(u32 *)cmd_real, hdd_context::on_command_done,
                                   &m_ctx);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                m_ctx.start_next(this);
                return;
            }
        }
        break;
    case 34: {
        spin_lock::guard g(m_lock);
        begin_bring_up();
        return;
    }
    case 35:
        if (m_lba48)
            rc = m_port->flush_cache_ext(m_drive, hdd_context::on_flush_done, &m_ctx);
        else
            rc = m_port->flush_cache(m_drive, hdd_context::on_flush_done, &m_ctx);
        break;
    case 38:
        if (data_size != 0 && data_real != 0) {
            rc = m_port->read_alt_status(m_drive, (void *)data_real);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                m_ctx.start_next(this);
                return;
            }
        }
        break;
    case 39:
        if (data_size != 0 && data_real != 0) {
            rc = m_port->read_error_reg(m_drive, (void *)data_real);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                m_ctx.start_next(this);
                return;
            }
        }
        break;
    case 40:
        if (cmd_size > 15) {
            rc = m_port->set_partition(m_drive, ((u64 *)cmd_real)[0], ((u64 *)cmd_real)[1]);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                m_ctx.start_next(this);
            }
        }
        break;
    case 49:
        if (m_lba48)
            rc = m_port->flush_cache_ext(m_drive, hdd_context::on_command_done, &m_ctx);
        else
            rc = m_port->flush_cache(m_drive, hdd_context::on_command_done, &m_ctx);
        break;
    case 50:
        rc = m_port->standby_immediate(m_drive, hdd_context::on_command_done, &m_ctx);
        break;
    case 51:
        if (data_size > 15 && data_real != 0) {
            rc = m_port->get_error_report(m_drive, (void *)data_real);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                m_ctx.start_next(this);
                return;
            }
        }
        break;
    }
    if (rc == 0)
        return;
    m_ctx.complete(this, tag, rc);
    m_ctx.start_next(this);
}

int hdd_device::queue_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                              u32 data_size, u64 tag, int real)
{
    u64 reals[2] = { 0, 0 };
    int rc;
    spin_lock::guard g(m_lock);
    if (cmd > 51 || !((1UL << cmd) & 0xE01EE18010004UL)
        || (!real && cmd_size != 0 && translate_current(cmd_addr, cmd_size, &reals[0]) != 0))
        return -17;
    if (data_size != 0 && translate_current(data_addr, data_size, &reals[1]) != 0)
        reals[1] = 0;
    u32 sub = cmd == 2 && cmd_size != 0 ? ((u8 *)reals[0])[11] : 0;
    if (check_access(lpar, 1, sub | ((u64)cmd << 32), 1) != 0)
        return -4;
    pata_port *p = m_port;
    patac_lwsync();
    int idle = p->m_idle;
    if (m_ctx.m_requests[m_ctx.m_head].m_state == 1 && idle == 1) {
        m_ctx.m_requests[m_ctx.m_head].m_state = 2;
        m_ctx.m_requests[m_ctx.m_head].m_tag = tag;
        issue_command(cmd, cmd_addr, cmd_size, reals[0], data_addr, data_size, reals[1], tag, lpar);
        return 0;
    }
    bool held;
    if (m_ctx.m_requests[m_ctx.m_head].m_state != 1 || idle == 1) {
        held = false;
    } else {
        held = true;
        m_ctx.m_requests[m_ctx.m_head].m_state = 4;
    }
    u32 i = m_ctx.m_head;
    int n = 16;
    u32 at;
    for (;;) {
        at = i++;
        if (m_ctx.m_requests[at].m_state == 1)
            break;
        if (i > 15)
            i = 0;
        if (--n == 0) {
            rc = -9;
            if (held)
                m_ctx.m_requests[m_ctx.m_head].m_state = 1;
            return rc;
        }
    }
    if (real) {
        if (!held)
            return -17;
        m_ctx.m_requests[m_ctx.m_head].m_state = 1;
        return -17;
    }
    m_ctx.m_requests[at].m_state = 0;
    m_ctx.m_requests[at].m_kind = 2;
    m_ctx.m_requests[at].m_tag = tag;
    m_ctx.m_requests[at].m_lpar = lpar;
    m_ctx.m_requests[at].c.cmd = cmd;
    m_ctx.m_requests[at].c.cmd_addr = cmd_addr;
    m_ctx.m_requests[at].c.cmd_real = reals[0];
    m_ctx.m_requests[at].c.cmd_size = cmd_size;
    m_ctx.m_requests[at].c.data_addr = data_addr;
    m_ctx.m_requests[at].c.data_real = reals[1];
    m_ctx.m_requests[at].c.data_size = data_size;
    if (held && !m_ctx.m_timer_armed)
        m_ctx.arm_timer();
    return 0;
}

long hdd_device::start_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                               u32 data_size, u64 *tag)
{
    return queue_command(lpar, cmd, cmd_addr, cmd_size, data_addr, data_size, *tag, false);
}

void hdd_context::on_command_done(void *arg, int status)
{
    volatile hdd_context *c = (hdd_context *)arg;
    c->next(status);
}

void hdd_context::on_pio_mode_set(void *arg, int status)
{
    volatile hdd_context *c = (hdd_context *)arg;
    if (status == 0)
        c->m_port->set_pio_timing((u8)c->m_pio_mode);
    c->next(status);
}

void hdd_context::bring_up(void *arg, int status)
{
    volatile hdd_context *c = (hdd_context *)arg;
    int rc = status;
    {
        spin_lock::guard g(c->m_hdd->m_lock);
        u16 *id = (u16 *)c->m_identify;
        switch (c->m_state) {
        case 0:
            rc = c->m_port->identify(c->m_hdd->m_drive, id, bring_up, (void *)c);
            if (rc == 0) {
                c->m_state = 1;
                return;
            }
            if (c->retry())
                return;
            goto failed;
        case 1: {
            if (status != 0) {
                if (c->retry(0))
                    return;
                goto failed;
            }
            char tmp[84];
            char serial[20];
            char model[40];
            char firmware[8];
            id_string(serial, tmp, id + 10, 10);
            id_string(model, tmp, id + 27, 20);
            id_string(firmware, tmp, id + 23, 4);
            c->m_port->set_id_strings(c->m_hdd->m_drive, serial, model, firmware);
            if (!(id[0] & 0x400)) {
                id_string(tmp, id + 10, 10);
                id_string(tmp, id + 27, 20);
                id_string(tmp, id + 23, 4);
            }
            hdd_device *d = c->m_hdd;
            u16 pio = id_word(id[64]);
            u16 cmds = id_word(id[86]);
            d->m_flush_ext = (cmds & 0x2000) != 0;
            d->m_lba48 = (cmds & 0x400) != 0;
            c->m_pio_mode = pio & 2 ? 4 : pio & 1 ? 3 : 0;
            u32 mode = ata_udma_mode(c->m_port, (u8)(id[88] >> 8));
            u16 sata = id_word(id[76]);
            c->m_hdd->m_sata = sata != 0 && sata != 0xFFFF;
            c->m_state = 2;
            rc = c->m_port->set_transfer_mode(c->m_hdd->m_drive, mode, c->m_hdd->m_sata, bring_up,
                                              &c->m_hdd->m_ctx);
            if (rc == 0)
                return;
            if (c->retry(1))
                return;
            goto failed;
        }
        case 2:
            if (status != 0) {
                if (c->retry(1))
                    return;
                goto failed;
            }
            c->m_state = 3;
            rc = c->m_port->set_pio_mode(c->m_hdd->m_drive, c->m_pio_mode, bring_up,
                                         &c->m_hdd->m_ctx);
            if (rc == 0)
                return;
            if (c->retry(2))
                return;
            goto failed;
        case 3:
            if (status != 0) {
                if (c->retry(2))
                    return;
                goto failed;
            }
            c->m_port->set_pio_timing((u8)c->m_pio_mode);
            c->m_state = 4;
            rc = c->m_port->smart_enable(c->m_hdd->m_drive, bring_up, &c->m_hdd->m_ctx);
            if (rc == 0)
                return;
            if (c->retry(3))
                return;
            goto failed;
        case 4:
            if (status != 0) {
                if (c->retry(3))
                    return;
                goto failed;
            }
            if (c->m_hdd->m_lba48)
                c->m_hdd->m_n_sectors = (u64)id_word(id[103]) << 48
                                        | ((u64)id_word(id[102]) << 32 & 0xFFFF00000000UL)
                                        | (u64)(u32)(id_word(id[101]) << 16) | id_word(id[100]);
            else
                c->m_hdd->m_n_sectors = (u32)(id_word(id[61]) << 16) | id_word(id[60]);
            break;
        default:
            break;
        }
        c->m_hdd->set_n_blocks(c->m_hdd->m_n_sectors);
        c->m_hdd->set_blk_size(512);
    }
failed:
    if (c->m_callback)
        c->m_callback(c->m_callback_arg, rc);
    c->next(rc);
}

void hdd_context::on_retry(void *arg)
{
    volatile hdd_context *c = (hdd_context *)arg;
    c->m_retry_armed = 0;
    hdd_device *d = c->m_hdd;
    (void)d;
    bring_up((void *)c, 0);
}

void hdd_context::on_rw_done(void *arg, int status)
{
    volatile hdd_context *c = (hdd_context *)arg;
    if (status != 0) {
        u8 error;
        c->m_port->read_error(c->m_hdd->m_drive, &error);
        c->m_port->print("HDD ");
        c->m_port->print_num(c->m_hdd->m_drive, 2, 10);
        c->m_port->print(" result:0x");
        c->m_port->print_num(status, 8, 16);
        c->m_port->print(" Err:0x");
        c->m_port->print_num(error, 4, 16);
        c->m_port->print(" lsn:");
        c->m_port->print_num(c->m_start, 12, 16);
        c->m_port->print(" num:");
        c->m_port->print_num(c->m_count, 8, 16);
        c->m_port->print(" flag:");
        c->m_port->print_num(c->m_flags, 8, 16);
        c->m_port->print(" tag:");
        c->m_port->print_num(c->m_tag, 8, 16);
        c->m_port->print("\n");
    }
    c->next(status);
}

void hdd_context::on_flush_done(void *arg, int status)
{
    volatile hdd_context *c = (hdd_context *)arg;
    if (status != 0)
        c->next(status);
    switch (c->m_state) {
    case 0: {
        int rc = c->m_port->smart_save_attributes(c->m_hdd->m_drive, on_flush_done,
                                                  &c->m_hdd->m_ctx);
        if (rc != 0) {
            c->next(rc);
            break;
        }
        c->m_state++;
        break;
    }
    case 1:
        c->next(status);
        break;
    }
}

void hdd_context::on_write_cache_set(void *arg, int status)
{
    volatile hdd_context *c = (hdd_context *)arg;
    if (status != 0) {
        u8 error;
        c->m_port->read_error(c->m_hdd->m_drive, &error);
    } else {
        c->m_write_cache ^= 1;
    }
    int rc;
    if (c->m_flags & 0x20UL)
        rc = c->m_port->verify(c->m_hdd->m_drive, c->m_start, c->m_count, 512, c->m_addr,
                               c->m_lpar, c->m_flags, ((void)c->m_hdd, on_rw_done), (void *)c);
    else if (c->m_hdd->m_lba48)
        rc = c->m_port->read_write_ext(c->m_hdd->m_drive, c->m_start, c->m_count, 512, c->m_addr,
                                       c->m_lpar, c->m_flags, ((void)c->m_hdd, on_rw_done),
                                       (void *)c);
    else
        rc = c->m_port->read_write(c->m_hdd->m_drive, c->m_start, c->m_count, 512, c->m_addr,
                                   c->m_lpar, c->m_flags, ((void)c->m_hdd, on_rw_done), (void *)c);
    if (rc != 0)
        c->next(rc);
}

void hdd_context::on_timer(void *arg)
{
    volatile hdd_context *c = (hdd_context *)arg;
    c->m_timer_armed = 0;
    pata_port *p = c->m_port;
    patac_lwsync();
    if (p->m_idle == 1) {
        spin_lock::guard g(c->m_hdd->m_lock);
        c->start_next(c->m_hdd);
    } else {
        (void)c->m_hdd;
        if (!c->m_timer_armed)
            c->arm_timer();
    }
}
