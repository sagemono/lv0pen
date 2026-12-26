#define PATAC_DRIVER_UNIT
#include "iosys_patac.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;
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

u64 bdvd_device::get_meddling()
{
    loader_param_table *t = loader_params();
    u64 config;
    if (t != 0 && (u8)loader_param_get(t, "sys.hw.config", &config))
        return ((config >> 60) ^ 1) & 1;
    return 0;
}

void bdvd_context::on_media(void *arg)
{
    volatile bdvd_context *c = (bdvd_context *)arg;
    c->m_bdvd->raise_owners(1);
}

bdvd_device::bdvd_device(storage_manager *m, u64 a, pata_port *port, storage_device *owner, u64 drive)
    : storage_dma_device(m, a, owner->get_bus_device()), m_owner(owner), m_port(port),
      m_drive(drive)
{
    m_ctx.m_port = port;
    m_ctx.m_state = 0;
    m_ctx.m_bdvd = this;
    m_ctx.m_aborted_tag = 0;
    m_ctx.m_aborted = 0;
    m_ctx.m_timer_armed = 0;
    m_lock = &port->m_device_lock;
    m_ctx.m_retry_armed = 0;
    __builtin_memset(m_ctx.m_revision, 0, sizeof m_ctx.m_revision);
    m_port->set_media_callback(bdvd_context::on_media, &m_ctx);
    for (u32 i = 0; i < 16; i++)
        m_ctx.m_requests[i].m_state = 1;
    m_ctx.m_head = 0;
    m_upload_sizes[0] = 260;
    m_upload_sizes_b[1] = 4008;
    m_upload_sizes_b[0] = 1028;
    m_upload_sizes_b[3] = 14228;
    m_upload_sizes[1] = 8004;
    m_upload_sizes_b[2] = 3588;
    m_upload_sizes[2] = 8004;
    m_upload_sizes_b[4] = 14084;
    m_upload_sizes_b[5] = 11604;
}

int bdvd_device::confirm_request(u64 tag)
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

int bdvd_device::abort_request(u64 tag)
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

void bdvd_device::start_next(volatile bdvd_context *c)
{
    for (;;) {
        u64 j = c->m_head;
        u32 i;
        do {
            c->m_requests[j].m_state = 1;
            i = c->m_head + 1;
            if (i > 15)
                i = 0;
            j = i;
        } while (c->m_requests[j].m_state == 3);
        if (c->m_requests[j].m_state == 1)
            return;
        c->m_head = i;
        c->m_requests[c->m_head].m_state = 2;
        c->m_reread = 0;
        switch (c->m_requests[j].m_kind) {
        case 1: {
            u64 start = c->m_requests[j].rw.start;
            u32 count = c->m_requests[j].rw.count;
            u64 addr = c->m_requests[j].rw.addr;
            u32 flags = c->m_requests[j].rw.flags;
            u64 tag = c->m_requests[j].m_tag;
            u64 lpar = c->m_requests[j].m_lpar;
            m_ctx.m_start = start;
            m_ctx.m_count = count;
            m_ctx.m_flags = flags;
            m_ctx.m_addr = addr;
            m_ctx.m_lpar = lpar;
            m_ctx.m_tag = tag;
            m_ctx.m_state = 0;
            int rc = m_port->read(m_drive, start, count, 2048, addr, lpar,
                                  flags, bdvd_context::on_rw_done, &m_ctx);
            if (rc == 0)
                return;
            m_ctx.complete(this, tag, rc);
            c = &m_ctx;
            continue;
        }
        case 2:
            issue_command(c->m_requests[j].c.cmd, c->m_requests[j].c.cmd_addr,
                          c->m_requests[j].c.cmd_size, c->m_requests[j].c.cmd_real,
                          c->m_requests[j].c.data_addr, c->m_requests[j].c.data_size,
                          c->m_requests[j].c.data_real, c->m_requests[j].m_tag,
                          c->m_requests[j].m_lpar);
            return;
        }
        return;
    }
}

void bdvd_device::issue_command(u32 cmd, u64 cmd_addr, u32 cmd_size, u64 cmd_real, u64 data_addr,
                                u32 data_size, u64 data_real, u64 tag, u64 lpar)
{
    m_ctx.m_tag = tag;
    m_ctx.m_state = 0;
    m_ctx.m_upload_kind = 0;
    m_ctx.m_upload_addr = 0;
    m_ctx.m_lpar = lpar;
    int rc = 0x2050000;
    switch (cmd) {
    case 1:
        if (cmd_size > 55) {
            *(bdvd_packet_bytes *)&m_ctx.m_packet = *(bdvd_packet_bytes *)cmd_real;
            if ((m_ctx.m_packet.m_direction == 1 || m_ctx.m_packet.m_direction == 2)
                && data_size != 0 && data_real == 0)
                break;
            rc = m_port->packet(m_drive, data_addr, lpar, &m_ctx.m_packet,
                                bdvd_context::on_command_done, &m_ctx);
        }
        break;
    case 2:
        if (cmd_size > 31) {
            *(hdd_ata_command_bytes *)&m_ctx.m_command = *(hdd_ata_command_bytes *)cmd_real;
            if ((m_ctx.m_command.m_direction == 1 || m_ctx.m_command.m_direction == 2)
                && data_size != 0 && data_real == 0)
                break;
            rc = m_port->taskfile(m_drive, data_addr, lpar, &m_ctx.m_command,
                                  bdvd_context::on_command_done, &m_ctx);
        }
        break;
    case 16:
        if (data_size > 7 && data_real != 0) {
            rc = m_port->read_capacity(m_drive, data_real, bdvd_context::on_command_done, &m_ctx);
        }
        break;
    case 17:
        if (data_size > 3 && data_real != 0) {
            rc = m_port->get_configuration(m_drive, data_real, bdvd_context::on_command_done, &m_ctx);
        }
        break;
    case 19:
        if (cmd_size > 3 && data_real != 0) {
            atapi_toc_format f = *(atapi_toc_format *)cmd_real;
            rc = m_port->read_toc(m_drive, f, data_real, data_size, bdvd_context::on_command_done,
                                  &m_ctx);
        }
        break;
    case 20:
        if (cmd_size > 7) {
            u8 *cdb = (u8 *)m_ctx.m_identify;
            for (int i = 0; i < 10; i++)
                cdb[i] = 0;
            u32 lba = ((u32 *)cmd_real)[0];
            cdb[1] = lba >> 24;
            cdb[2] = lba >> 16;
            cdb[3] = lba >> 8;
            cdb[4] = lba;
            u32 len = ((u32 *)cmd_real)[1];
            cdb[5] = len >> 16;
            cdb[6] = len >> 8;
            cdb[7] = len;
            cdb[8] |= 0x10;
            atapi_read_cd_flags flags = { { cdb[8], cdb[9] }, { 0 } };
            rc = m_port->read_cd(m_drive, *(atapi_read_cd *)cdb, flags, 2352, data_addr, lpar,
                                 bdvd_context::on_command_done, &m_ctx);
        }
        break;
    case 25:
        if (cmd_size > 15) {
            bdvd_read_cd_args *a = (bdvd_read_cd_args *)cmd_real;
            atapi_read_cd_flags flags = { { a->flags[0], a->flags[1] }, { 0 } };
            rc = m_port->read_cd(m_drive, a->cmd, flags, a->sector_size, data_addr, lpar,
                                 bdvd_context::on_command_done, &m_ctx);
        }
        break;
    case 26:
        if (data_size > 11 && data_real != 0) {
            u32 *out = (u32 *)data_real;
            rc = m_port->get_media_event(m_drive, out, out + 1, out + 2, bdvd_context::on_command_done,
                                    &m_ctx);
        }
        break;
    case 27:
        if (cmd_size > 3) {
            rc = m_port->set_transfer_mode(m_drive, *(u32 *)cmd_real, 0,
                                           bdvd_context::on_command_done, &m_ctx);
        }
        break;
    case 28:
        if (cmd_size > 3) {
            m_ctx.m_pio_mode = *(u32 *)cmd_real;
            rc = m_port->set_pio_mode(m_drive, *(u32 *)cmd_real, bdvd_context::on_pio_mode_set,
                                      &m_ctx);
        }
        break;
    case 33:
        if (cmd_size > 3) {
            rc = m_port->set_reset(m_drive, *(u32 *)cmd_real, bdvd_context::on_command_done,
                                    &m_ctx);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                start_next(&m_ctx);
                return;
            }
        }
        break;
    case 36:
        if (cmd_size > 11) {
            u32 *p = (u32 *)cmd_real;
            rc = m_port->start_stop(m_drive, p[0], p[1], p[2], bdvd_context::on_command_done,
                                    &m_ctx);
        }
        break;
    case 38:
        if (data_size != 0 && data_real != 0) {
            rc = m_port->read_alt_status(m_drive, (void *)data_real);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                start_next(&m_ctx);
                return;
            }
        }
        break;
    case 39:
        if (data_size != 0 && data_real != 0) {
            rc = m_port->read_error_reg(m_drive, (void *)data_real);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                start_next(&m_ctx);
                return;
            }
        }
        break;
    case 41:
        if (cmd_size > 3 && data_real != 0) {
            m_ctx.m_upload_kind = *(u32 *)cmd_real;
            m_ctx.m_upload_addr = data_addr;
            u32 size = *(u32 *)cmd_real != 0 ? m_upload_sizes_b[0] : m_upload_sizes[0];
            m_ctx.m_state++;
            rc = m_port->upload(m_drive, data_addr, lpar, *(u32 *)cmd_real, 0, size,
                                bdvd_context::on_upload, &m_ctx);
            if (rc == 0)
                return;
            m_ctx.m_state = 0;
        }
        break;
    case 48:
        if (cmd_size > 3) {
            rc = m_port->set_auto_sense(m_drive, *(u32 *)cmd_real, bdvd_context::on_command_done,
                                    &m_ctx);
            if (rc == 0) {
                m_ctx.complete(this, m_ctx.m_tag, 0);
                start_next(&m_ctx);
                return;
            }
        }
        break;
    }
    if (rc == 0)
        return;
    m_ctx.complete(this, tag, rc);
    start_next(&m_ctx);
}

int bdvd_device::queue_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                               u32 data_size, u64 tag, int real)
{
    u64 reals[2] = { 0, 0 };
    spin_lock::guard g(m_lock);
    if (cmd > 48 || !((1UL << cmd) & 0x102D21E1B0006UL)
        || (!real && cmd_size != 0 && translate_current(cmd_addr, cmd_size, &reals[0]) != 0))
        return -17;
    if (data_size != 0 && translate_current(data_addr, data_size, &reals[1]) != 0)
        reals[1] = 0;
    if (!real) {
        u32 sub;
        if (cmd == 1 && cmd_size != 0)
            sub = *(u8 *)reals[0];
        else if (cmd == 2 && cmd_size != 0)
            sub = ((u8 *)reals[0])[11];
        else
            sub = 0;
        if (check_access(lpar, 1, sub | ((u64)cmd << 32), 1) != 0)
            return -4;
    }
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
            if (held)
                m_ctx.m_requests[m_ctx.m_head].m_state = 1;
            return -9;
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
    m_ctx.m_requests[at].c.cmd = cmd;
    m_ctx.m_requests[at].c.cmd_addr = cmd_addr;
    m_ctx.m_requests[at].c.cmd_real = reals[0];
    m_ctx.m_requests[at].c.cmd_size = cmd_size;
    m_ctx.m_requests[at].c.data_addr = data_addr;
    m_ctx.m_requests[at].c.data_real = reals[1];
    m_ctx.m_requests[at].c.data_size = data_size;
    m_ctx.m_requests[at].m_tag = tag;
    m_ctx.m_requests[at].m_lpar = lpar;
    if (held && !m_ctx.m_timer_armed)
        m_ctx.arm_timer();
    return 0;
}

long bdvd_device::start_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                                u32 data_size, u64 *tag)
{
    return queue_command(lpar, cmd, cmd_addr, cmd_size, data_addr, data_size, *tag, false);
}

void bdvd_context::on_command_done(void *arg, int status)
{
    volatile bdvd_context *c = (bdvd_context *)arg;
    c->next(status);
}

void bdvd_context::on_pio_mode_set(void *arg, int status)
{
    volatile bdvd_context *c = (bdvd_context *)arg;
    if (status == 0)
        c->m_port->set_pio_timing((u8)c->m_pio_mode);
    c->next(status);
}

void bdvd_context::on_upload(void *arg, int status)
{
    volatile bdvd_context *c = (bdvd_context *)arg;
    if (status != 0) {
        c->next(status);
        return;
    }
    if ((c->m_upload_kind == 0 ? 3u : 6u) <= (u32)c->m_state) {
        c->next(0);
        return;
    }
    u64 offset = 0;
    for (u32 i = 0; i < (u32)c->m_state; i++)
        offset += c->m_upload_kind == 0 ? c->m_bdvd->m_upload_sizes[i]
                                        : c->m_bdvd->m_upload_sizes_b[i];
    u32 size = c->m_upload_kind == 0 ? c->m_bdvd->m_upload_sizes[(u32)c->m_state]
                                     : c->m_bdvd->m_upload_sizes_b[(u32)c->m_state];
    int rc = c->m_port->upload(c->m_bdvd->m_drive, c->m_upload_addr + offset, c->m_lpar,
                               c->m_upload_kind, c->m_state, size, on_upload, &c->m_bdvd->m_ctx);
    if (rc != 0) {
        c->next(rc);
        return;
    }
    c->m_state++;
}

void bdvd_context::on_rw_done(void *arg, int status)
{
    volatile bdvd_context *c = (bdvd_context *)arg;
    u32 key = (status >> 16) & 0xFF;
    int rc = 0;
    if (status != 0) {
        rc = status;
        if ((status & 0xFFFFFF) == 0x40800 && c->m_reread == 0) {
            spin_lock::guard g(c->m_bdvd->m_lock);
            c->m_state = 0;
            if (c->m_port->read(c->m_bdvd->m_drive, c->m_start, c->m_count, 2048, c->m_addr,
                                c->m_lpar, c->m_flags, ((void)c->m_bdvd, on_rw_done),
                                (void *)c) == 0) {
                c->m_reread++;
                return;
            }
        }
        if (key - 3 <= 1) {
            c->m_port->print("BDVD result:0x");
            c->m_port->print_num(status, 8, 16);
            c->m_port->print(" rev:");
            c->m_port->print((const char *)c->m_revision);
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
    }
    c->next(rc);
}

void bdvd_context::on_timer(void *arg)
{
    volatile bdvd_context *c = (bdvd_context *)arg;
    c->m_timer_armed = 0;
    pata_port *p = c->m_port;
    patac_lwsync();
    if (p->m_idle == 1) {
        spin_lock::guard g(c->m_bdvd->m_lock);
        c->m_bdvd->start_next((bdvd_context *)c);
    } else {
        (void)c->m_bdvd;
        if (!c->m_timer_armed)
            c->arm_timer();
    }
}

long bdvd_device::start_rw(u64 lpar, u64 start, u32 count, u64 addr, u32 flags, u64 *tag)
{
    if (addr == 0)
        return -17;
    if (count == 0) {
        on_complete(*tag, 0);
        return 0;
    }
    int rc;
    spin_lock::guard g(m_lock);
    pata_port *p = m_port;
    patac_lwsync();
    int idle = p->m_idle;
    if (m_ctx.m_requests[m_ctx.m_head].m_state != 1 || idle != 1) {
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
        m_ctx.m_requests[at].rw.real = 0;
        m_ctx.m_requests[at].m_tag = *tag;
        m_ctx.m_requests[at].m_lpar = lpar;
        if (held && !m_ctx.m_timer_armed)
            m_ctx.arm_timer();
        rc = 0;
        return rc;
    }
    m_ctx.m_requests[m_ctx.m_head].m_state = 2;
    m_ctx.m_requests[m_ctx.m_head].m_tag = *tag;
    u64 t = *tag;
    m_ctx.m_reread = 0;
    m_ctx.m_start = start;
    m_ctx.m_count = count;
    m_ctx.m_flags = flags;
    m_ctx.m_addr = addr;
    m_ctx.m_lpar = lpar;
    m_ctx.m_tag = t;
    m_ctx.m_state = 0;
    rc = p->read(m_drive, start, count, 2048, addr, lpar, flags, bdvd_context::on_rw_done,
                 &m_ctx);
    if (rc != 0) {
        m_ctx.complete(this, t, rc);
        start_next(&m_ctx);
    }
    rc = 0;
    return rc;
}

void bdvd_context::bring_up(void *arg, int status)
{
    bdvd_context *c = (bdvd_context *)arg;
    int rc = status;
    {
        spin_lock::guard g(c->m_bdvd->m_lock);
        u16 *id = c->m_identify;
        switch (c->m_state) {
        case 0:
            rc = c->m_port->identify_packet(c->m_bdvd->m_drive, id, bring_up, c);
            if (rc == 0) {
                c->m_state = 1;
                return;
            }
            status = rc;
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
            id_string(serial, tmp, id + 10, 10);
            id_string(model, tmp, id + 27, 20);
            id_string(c->m_revision, tmp, id + 23, 4);
            c->m_port->set_id_strings(c->m_bdvd->m_drive, serial, model, c->m_revision);
            if (!(id[0] & 0x400)) {
                id_string(tmp, id + 10, 10);
                id_string(tmp, id + 27, 20);
                id_string(tmp, id + 23, 4);
            }
            u16 pio = id_word(id[64]);
            c->m_pio_mode = pio & 2 ? 4 : pio & 1 ? 3 : 0;
            u32 mode = ata_udma_mode(c->m_port, (u8)(id[88] >> 8));
            c->m_state = 2;
            rc = c->m_port->set_transfer_mode(c->m_bdvd->m_drive, mode, 0, bring_up,
                                              &c->m_bdvd->m_ctx);
            status = rc;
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
            c->m_bdvd->set_n_blocks(0x7FFFFFFF);
            c->m_bdvd->set_blk_size(2048);
            c->m_state = 3;
            rc = c->m_port->set_pio_mode(c->m_bdvd->m_drive, c->m_pio_mode, bring_up,
                                         &c->m_bdvd->m_ctx);
            status = rc;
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
            rc = c->m_port->mode_select(c->m_bdvd->m_drive, 1, 5, bring_up, &c->m_bdvd->m_ctx);
            status = rc;
            if (rc == 0)
                return;
            if (c->retry(3))
                return;
            goto failed;
        default:
            break;
        }
        if (c->m_state == 4 && status != 0) {
            status = 0;
            rc = 0;
            if (c->retry(3))
                return;
            goto failed;
        }
    }
failed:
    if (c->m_callback)
        c->m_callback(c->m_callback_arg, status);
    c->complete(c->m_bdvd, c->m_tag, rc);
}

void bdvd_context::on_retry(void *arg)
{
    volatile bdvd_context *c = (bdvd_context *)arg;
    c->m_retry_armed = 0;
    bdvd_device *d = c->m_bdvd;
    (void)d;
    bring_up((void *)c, 0);
}

int bdvd_device::start(u64 tag, ata_callback cb, void *arg)
{
    m_ctx.m_timer_ptr = &m_ctx.m_timer;
    m_ctx.m_retry_ptr = &m_ctx.m_retry;
    u64 clk;
    if ((u8)loader_param_get(loader_params(), "be.0.tb_clk", &clk))
        m_ctx.m_tb_clk = clk / 1000000;
    else
        m_ctx.m_tb_clk = 16;
    spin_lock::guard g(m_lock);
    m_ctx.m_tag = tag;
    m_ctx.m_callback = cb;
    m_ctx.m_callback_arg = arg;
    m_ctx.m_state = 1;
    m_ctx.m_retries = 0;
    if (m_port->identify_packet(m_drive, m_ctx.m_identify, bdvd_context::bring_up, &m_ctx) != 0) {
        m_ctx.m_state = 0;
        m_ctx.m_retries = 1;
        m_ctx.schedule_retry();
    }
    return 0;
}
