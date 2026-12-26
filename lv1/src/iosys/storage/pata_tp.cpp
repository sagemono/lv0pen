#define PATAC_DRIVER_UNIT
#define ATAPI_DMA_BOOL
#define MEDIA_STATUS_U32
#include "iosys_patac.h"
#include "unit_counter.h"

static second_unit s_second_unit;

u8 g_patac_hob;

void pata_tp::transfer_pio(ata_port *port, u32 len)
{
    u32 rest = len;
    u32 pad = 0;
    long total = (long)port->m_block_size * port->m_count;
    if ((u32)(port->m_block_size * port->m_count) < len + port->m_offset) {
        rest = total - port->m_offset;
        pad = len + port->m_offset - total;
    }
    if ((u32)total == 0) {
        pad = rest;
        rest = 0;
    }
    u64 done = 0;
    bool bounced = false;
    u8 bounce[512];
    u64 n;
    for (u64 ea = port->m_buf + port->m_offset; ; ea += n) {
        u8 *p;
        u64 avail;
        u32 tail;
        if (port->m_mapped) {
            n = rest;
            tail = pad;
            rest = 0;
            p = (u8 *)ea;
        } else {
            if (m_patac->translate(ea, port->m_lpar, (u64 *)&p, &avail) != 0) {
                bounced = true;
                memset_stub(bounce, 0, 512);
                p = bounce;
                avail = 512;
            }
            n = rest;
            if (n > avail)
                n = avail;
            if (rest <= avail)
                tail = pad;
            else
                tail = 0;
            rest -= n;
        }
        n = (u32)n;
        done += n;
        if (port->m_cmd == 2 || port->m_cmd == 17 || port->m_cmd == 13)
            read_pio(p, n, tail);
        else
            write_pio(p, n, tail);
        if (rest == 0)
            break;
    }
    port->m_offset += (u32)done;
    if (bounced)
        port->m_status = 0x2050000;
}

int pata_tp::finish_packet(atapi_packet *p)
{
    long n = 0;
    m_patac->flush();
    signed char st;
    do {
        n++;
        st = m_patac->read_alt_status();
        if (st & 1)
            return 0x2020000;
        if (n == 15000002) {
            m_patac->print("BDVD: Drive Not ready Timeout\n");
            return 0x2020000;
        }
    } while (st < 0 || !(st & 8));
    m_patac->clear_interrupt();
    u32 mask = m_patac->take_interrupt_status();
    write_packet(p->cdb, p->cdb_len);
    switch (p->protocol) {
    case 0: case 1: case 2:
        m_patac->start_timeout(30000000);
        m_patac->enable_interrupt(mask);
        return 0;
    case 3:
        m_patac->start_dma(p->dma_read);
        m_patac->enable_interrupt(mask);
        return 0;
    default:
        m_patac->enable_interrupt(mask);
        return 0x2050000;
    }
}

int pata_tp::send_packet(atapi_target target, atapi_packet *p)
{
    patac_eieio();
    ata_taskfile *tf = &m_port->m_last_tf;
    __builtin_memset(tf, 0, sizeof *tf);
    __builtin_memcpy(&m_port->m_last_packet, p, sizeof *p);
    volatile ata_port *vp = m_port;
    vp->m_atapi_dma = 0;
    vp->m_interrupts = 0;
    u8 regs[7];
    regs[0] = p->protocol == 3 ? (p->dma_read == 1 ? 5 : 1) : 0;
    regs[5] = target.drive << 4;
    regs[1] = 0;
    regs[2] = 0;
    regs[3] = 0;
    regs[4] = 0;
    regs[6] = 0xA0;
    if (p->protocol == 3)
        m_patac->set_dma(p->dma_read, p->buf, p->len);
    int rc = select_device(regs[5]);
    if (rc != 0)
        return rc;
    write_packet_regs(regs);
    write_command(regs[6]);
    return finish_packet(p);
}

void pata_tp::read_status(ata_status *out)
{
    ata_regs r;
    ata_taskfile tf;
    memset_stub(&tf, 0, sizeof tf);
    tf.lba48 = out->lba48;
    read_taskfile(&r, &tf);
    out->error = r.error;
    out->count = r.count;
    out->lba_low = r.lba_low;
    out->lba_mid = r.lba_mid;
    out->lba_high = r.lba_high;
    out->device = r.device;
    out->status = r.status;
}

int pata_tp::ata_command(atapi_target t, ata_taskfile *tf, ata_regs *regs)
{
    u8 drive = t.drive;
    patac_eieio();
    ata_port *port = m_port;
    port->m_xfer_status = 0;
    port->m_xfer_pending = 0;
    port->m_xfer_done = 0;
    port->m_xfer_count = 0;
    port->m_xfer_error = 0;
    atapi_packet *pk = &port->m_last_packet;
    __builtin_memset(pk, 0, sizeof *pk);
    __builtin_memcpy(&m_port->m_last_tf, tf, sizeof *tf);
    volatile ata_port *vp = m_port;
    vp->m_atapi_dma = 0;
    vp->m_interrupts = 0;
    if (tf->protocol == 3)
        m_patac->set_dma(tf->dma_read, tf->buf, tf->len);
    tf->device = ((drive << 4) & 0x10) | tf->device;
    int rc = select_device(tf->device);
    if (rc != 0)
        return rc;
    write_taskfile(tf);
    m_patac->clear_interrupt();
    u32 mask = m_patac->take_interrupt_status();
    write_command(tf->command);
    m_patac->flush();
    switch (tf->protocol) {
    case 2: {
        signed char st;
        for (;;) {
            st = m_patac->read_alt_status();
            if (st & 1)
                break;
            if (st >= 0 && (st & 8))
                break;
        }
        if (st & 8)
            transfer_pio(m_port, 512);
    }
    case 0:
    case 1:
        m_patac->start_timeout(30000000);
        m_patac->enable_interrupt(mask);
        break;
    case 3:
        m_patac->start_dma(tf->dma_read);
        m_patac->enable_interrupt(mask);
        break;
    default:
        rc = -2;
        break;
    }
    return rc;
}

void ata_port::reset_timeout()
{
    m_cancel = 0;
    m_busy = 0;
    u64 ticks;
    switch (m_reset_state) {
    case 10:
        ticks = 2000;
        m_patac->assert_reset();
        m_reset_state = 11;
        m_wait = 0;
        break;
    case 11: {
        signed char st = m_patac->read_alt_status();
        if (st < 0) {
            if ((u32)m_wait > 1875)
                goto timeout;
            ticks = 16000;
            m_wait++;
            break;
        }
        if (st & 1)
            goto failed;
        m_wait = 0;
        m_reset_state = 12;
        ata_taskfile tf;
        tf.feature = 0xD8;
        tf.lba_mid = 0x4F;
        tf.lba_low = 0;
        tf.lba_high = 0xC2;
        tf.command = 0xB0;
        tf.lba48 = 0;
        tf.count = 0;
        tf.device = 0;
        if (m_tp->select_device(0) != 0)
            goto failed;
        m_tp->write_taskfile(&tf);
        m_patac->clear_interrupt();
        m_irq_mask = m_patac->take_interrupt_status();
        ticks = 100000;
        m_tp->write_command(tf.command);
        break;
    }
    case 12:
        if (!(m_patac->read_status() & 0x80)) {
            m_patac->clear_interrupt();
            m_patac->enable_interrupt(m_irq_mask);
            goto failed;
        }
        if ((u32)m_wait > 300) {
        timeout:
            m_reset_state = 0;
            m_wait = 0;
            goto done;
        }
        ticks = 100000;
        m_wait++;
        break;
    default:
        if (m_done_pending) {
            m_done_pending = 0;
            m_done(m_done_arg, m_result);
        }
        return;
    }
    start_timer(ticks);
    return;
failed:
    m_reset_state = 0;
done:
    m_status = 0x2080000;
    ata_owner_complete(m_owner, this);
    if (m_done_pending) {
        m_done_pending = 0;
        m_done(m_done_arg, m_result);
    }
}

void pata_tp::start_reset(bool hard)
{
    ata_port *port = m_port;
    if (port->m_no_cable) {
        port->m_busy = 0;
        return;
    }
    if (port->m_sata) {
        port->m_patac->set_led(1, 0);
        port = m_port;
    }
    u64 ticks;
    if (hard) {
        ticks = 25;
        port->m_reset_state = 1;
        port->m_patac->release_reset();
    } else {
        ticks = 5;
        port->m_reset_state = 2;
        port->m_patac->reset_on();
    }
    start_timer(ticks);
}

void ata_port::reset_handler()
{
    patac_lwsync();
    volatile ata_port *p = this;
    u8 cancel = m_cancel;
    if (cancel) {
        p->m_cancel = 0;
        p->m_busy = 0;
        if (p->m_done)
            p->m_done(p->m_done_arg, 0);
        return;
    }
    u64 ticks;
    if (m_reset_state == 2) {
        ticks = 2000;
        m_patac->reset_off();
        m_poll = cancel;
        m_retry = cancel;
        m_reset_state = 3;
    } else if (m_reset_state == 3) {
        signed char st = m_patac->read_alt_status();
        bool timeout = false;
        if (m_poll > 3750) {
            if (p->m_drive == 0)
                m_patac->print("Device: PATAC0:Reset Timeout\n");
            else if (p->m_drive == 1)
                m_patac->print("Device: PATAC1:Reset Timeout\n");
            else
                m_patac->print("Device: PATAC Reset Timeout\n");
            timeout = true;
        }
        if (st < 0 && !timeout) {
            p->m_poll++;
            if (p->m_hotplug && p->m_drive == 1 && m_patac->media_status(0) != 0) {
                p->m_tp->m_type[0] = 0xFF;
                p->m_tp->m_type[1] = 0xFF;
                p->m_reset_state = 0;
                p->m_state = 1;
                p->m_busy = 0;
                if (p->m_done)
                    p->m_done(p->m_done_arg, 0);
                return;
            }
            ticks = 16000;
        } else {
            int result = -(st & 1);
            if (timeout) {
                p->m_tp->m_type[0] = 0xFF;
                p->m_tp->m_type[1] = 0xFF;
            } else {
                p->m_tp->detect_devices();
                if (p->m_tp->m_type[0] == 0xFF && (u32)p->m_retry <= 1) {
                    p->m_poll = 0;
                    ticks = 700000;
                    p->m_retry++;
                    goto arm;
                }
            }
            if (m_hotplug) {
                if (p->m_drive == 0 && m_patac->media_status(2) != 0)
                    p->m_tp->m_type[1] = 0xFF;
                if (p->m_drive == 1) {
                    p->m_tp->m_type[1] = 0xFF;
                    if (m_patac->media_status(0) != 0)
                        p->m_tp->m_type[0] = 0xFF;
                }
            }
            p->m_reset_state = 0;
            p->m_state = 1;
            p->m_tp->end_lba48();
            p->m_busy = 0;
            if (p->m_done)
                p->m_done(p->m_done_arg, result);
            return;
        }
    } else if (m_reset_state == 1) {
        ticks = 2000;
        m_patac->assert_reset();
        m_patac->phy_setup();
        m_poll = cancel;
        m_retry = cancel;
        m_reset_state = 3;
    } else {
        reset_timeout();
        return;
    }
arm:
    start_timer(ticks);
}

void pata_tp::start_soft_reset()
{
    ata_port *port = m_port;
    u8 no_cable = port->m_no_cable;
    if (no_cable)
        return;
    if (port->m_sata) {
        port->m_patac->set_led(1, 0);
        port = m_port;
    }
    port->m_wait = no_cable;
    port->m_reset_state = 10;
    port->m_patac->release_reset();
    start_timer(25);
}

int pata_tp::device_type(int drive)
{
    return m_type[drive];
}

void pata_tp::write_pio(const u8 *buf, u32 len, u32 pad)
{
    if (buf != 0) {
        u32 words = len >> 1;
        const u8 *p = buf;
        for (u32 i = 0; i != words; i++) {
            m_patac->write_data((u16)((p[1] << 8) | p[0]));
            p += 2;
        }
        if (len & 1) {
            m_patac->write_data(*p);
            if (pad == 0)
                goto out;
            pad--;
        }
        u32 n = (pad >> 1) + (pad & 1);
        for (u32 i = 0; i != n; i++)
            m_patac->write_data(0);
    }
out:
    patac_eieio();
}

void pata_tp::write_packet(const u8 *cdb, u32 len)
{
    u64 words = len >> 1;
    for (u32 i = 0; i != words; i++)
        m_patac->write_data((u16)((cdb[(u64)i * 2 + 1] << 8) | cdb[(u64)i * 2]));
    patac_eieio();
}

void pata_tp::read_pio(u8 *buf, u32 len, u32 pad)
{
    if (buf != 0) {
        u32 words = len >> 1;
        u8 *p = buf;
        for (u32 i = 0; i != words; i++) {
            u16 w = m_patac->read_data();
            p[0] = w;
            p[1] = w >> 8;
            p += 2;
        }
        if (len & 1) {
            *p = m_patac->read_data();
            if (pad == 0)
                goto out;
            pad--;
        }
        u32 n = (pad >> 1) + (pad & 1);
        for (u32 i = 0; i != n; i++)
            m_patac->read_data();
    } else {
        u32 n = (len >> 1) + (len & 1);
        for (u32 i = 0; i != n; i++)
            m_patac->read_data();
    }
out:
    patac_eieio();
}

void pata_tp::write_command(u8 cmd)
{
    m_patac->write_command(cmd);
    m_patac->flush();
}

void pata_tp::write_packet_regs(const u8 *r)
{
    m_patac->write_feature(r[0]);
    m_patac->write_count(r[1]);
    m_patac->write_lba_low(r[2]);
    m_patac->write_byte_count_low(r[3]);
    m_patac->write_byte_count_high(r[4]);
    m_patac->write_device_head(r[5]);
    patac_eieio();
}

void pata_tp::end_lba48()
{
    m_patac->write_device_control(0);
    g_patac_hob = 0;
    patac_eieio();
}

int pata_tp::wait_host_idle()
{
    bool quiet = true;
    u64 i = 0;
    int rc;
    for (;;) {
        if ((u32)i > 22) {
            if (!m_patac->device_present())
                return 0x2033A00;
            if (quiet) {
                quiet = false;
                m_patac->print("wait_host_idle: Warning Wait Long \n");
            }
        }
        signed char st = m_patac->read_alt_status();
        if (st >= 0 && !(st & 8)) {
            rc = 0;
            break;
        }
        u32 d = (u32)i / 10;
        if (d != 0) {
            if (d < 3)
                m_patac->delay_short();
            else
                m_patac->delay_long();
        }
        if (__builtin_expect(++i == 3000000, 0)) {
            rc = 0x2020000;
            break;
        }
    }
    if (!quiet) {
        m_patac->print("wait_host_idle result: 0x");
        m_patac->print_num(rc, 8, 16);
        m_patac->print("\n");
    }
    return rc;
}

int pata_tp::select_device(u32 device)
{
    u8 cur = m_patac->read_device();
    if ((device & 0x10) == 0) {
        switch (cur & 0x10) {
        case 0:
            wait_host_idle();
            return 0;
        }
    } else {
        switch (cur & 0x10) {
        case 0:
            break;
        default:
            wait_host_idle();
            return 0;
        }
    }
    int rc = wait_host_idle();
    if (rc != 0)
        return rc;
    m_patac->write_device((u8)device);
    m_patac->flush();
    return wait_host_idle();
}

int pata_tp::wait_device_ready()
{
    bool quiet = true;
    u64 i = 0;
    int rc;
    signed char st;
    for (;;) {
        if ((u32)i > 22) {
            if (!m_patac->device_present())
                return 0x2033A00;
            if (quiet) {
                quiet = false;
                m_patac->print("wait_device_ready: Warning Wait Long \n");
            }
        }
        st = m_patac->read_alt_status();
        if (st >= 0) {
            rc = st & 1 ? 0x20B0000 : 0;
            break;
        }
        u32 d = (u32)i / 10;
        if (d != 0) {
            if (d < 3)
                m_patac->delay_short();
            else
                m_patac->delay_long();
        }
        if (__builtin_expect(++i == 3000000, 0)) {
            rc = 0x2020000;
            break;
        }
    }
    if (!quiet) {
        m_patac->print("wait_device_ready result: 0x");
        m_patac->print_num(rc, 8, 16);
        m_patac->print("\n");
    }
    return rc;
}

void pata_tp::detect_devices()
{
    int drive;
    for (drive = 0; drive <= 1; drive++) {
        m_type[drive] = 0xFF;
        for (int tries = 0; ; ) {
            m_patac->write_device((drive << 4) & 0xF0);
            m_patac->flush();
            if (m_patac->read_status() == 0xFF || wait_device_ready() != 0
                || (m_patac->read_error() & 0x7F) != 1)
                break;
            u8 dev = m_patac->read_device();
            bool last = tries++ == 4;
            if ((dev & 0x10) == drive << 4) {
                u8 mid = m_patac->read_lba_mid();
                u8 high = m_patac->read_lba_high();
                if (mid == 0x14) {
                    if (high == 0xEB) {
                        m_type[drive] = 1;
                        if (drive != 0)
                            m_type[drive] = 0xFF;
                    }
                } else if (mid == 0 && high == 0) {
                    m_type[drive] = 2;
                }
                break;
            }
            if (last)
                break;
        }
    }
    m_patac->write_device((drive << 4) & 0xF0);
    m_patac->flush();
    if (m_port->m_sata)
        m_type[1] = 0xFF;
}

void pata_tp::write_taskfile(ata_taskfile *tf)
{
    if (g_patac_hob)
        m_patac->write_device_control(2);
    else
        m_patac->write_device_control(0);
    patac_eieio();
    if (tf->lba48) {
        m_patac->write_feature(tf->feature >> 8);
        m_patac->write_feature(tf->feature & 0xFF);
        m_patac->write_count(tf->count >> 8);
        m_patac->write_count(tf->count & 0xFF);
        m_patac->write_lba_low(tf->lba_low >> 8);
        m_patac->write_lba_low(tf->lba_low & 0xFF);
        m_patac->write_lba_mid(tf->lba_mid >> 8);
        m_patac->write_lba_mid(tf->lba_mid & 0xFF);
        m_patac->write_lba_high(tf->lba_high >> 8);
        m_patac->write_lba_high(tf->lba_high & 0xFF);
        m_patac->write_device(0);
        m_patac->write_device(tf->device);
    } else {
        m_patac->write_feature(tf->feature & 0xFF);
        m_patac->write_count(tf->count & 0xFF);
        u8 cmd = tf->command;
        if (m_patac->m_owner->m_lba48_quirk && (cmd == 0xCA || cmd == 0xC8))
            m_patac->write_lba_low(tf->device & 0xF);
        m_patac->write_lba_low(tf->lba_low & 0xFF);
        m_patac->write_lba_mid(tf->lba_mid & 0xFF);
        m_patac->write_lba_high(tf->lba_high & 0xFF);
        m_patac->write_device(tf->device);
    }
    patac_eieio();
}

void pata_tp::read_taskfile(ata_regs *r, ata_taskfile *tf)
{
    r->error = m_patac->read_error();
    if (tf->lba48) {
        if (g_patac_hob)
            m_patac->write_device_control(2);
        else
            m_patac->write_device_control(0);
        patac_eieio();
        r->lba_low = m_patac->read_lba_low();
        r->lba_mid = m_patac->read_lba_mid();
        r->lba_high = m_patac->read_lba_high();
        if (g_patac_hob)
            m_patac->write_device_control(0x82);
        else
            m_patac->write_device_control(0x80);
        patac_eieio();
        r->lba_low = (m_patac->read_lba_low() << 8) | r->lba_low;
        r->lba_mid = (m_patac->read_lba_mid() << 8) | r->lba_mid;
        r->lba_high = (m_patac->read_lba_high() << 8) | r->lba_high;
        if (g_patac_hob)
            m_patac->write_device_control(2);
        else
            m_patac->write_device_control(0);
        patac_eieio();
    } else {
        r->lba_low = m_patac->read_lba_low();
        r->lba_mid = m_patac->read_lba_mid();
        r->lba_high = m_patac->read_lba_high();
    }
    r->device = m_patac->read_device();
    r->status = m_patac->read_status();
    patac_eieio();
}

u32 atapi_command::mode_sense(void *buf, u32 page, u32 len)
{
    clear_cdb();
    m_packet.cdb[0] = 0x4D;
    m_packet.cdb[7] = len >> 8;
    m_packet.cdb[2] = page;
    m_packet.buf = buf;
    m_packet.cdb[8] = len;
    m_packet.cdb_len = 12;
    m_packet.protocol = 3;
    m_packet.dma_read = 1;
    m_packet.len = len;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::get_configuration(u8 rt, u32 start, void *buf, u32 len)
{
    clear_all();
    memset_stub(buf, 0, len);
    m_packet.cdb[0] = 0x46;
    m_packet.cdb[1] = rt & 3;
    m_packet.cdb[2] = start >> 8;
    m_packet.cdb[3] = start;
    m_packet.cdb[7] = len >> 8;
    m_packet.cdb[8] = len;
    m_packet.cdb_len = 12;
    m_packet.protocol = 1;
    m_packet.dma_read = 1;
    m_packet.buf = buf;
    m_packet.len = len;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::read_capacity(u32 *buf)
{
    clear_cdb();
    buf[1] = 0;
    buf[0] = 0;
    m_packet.cdb[0] = 0x25;
    m_packet.buf = buf;
    m_packet.cdb_len = 12;
    m_packet.protocol = 1;
    m_packet.dma_read = 1;
    m_packet.len = 8;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::get_event_status(u8 classes, void *buf, u32 len)
{
    clear_all();
    memset_stub(buf, 0, len);
    m_packet.cdb[0] = 0x4A;
    m_packet.cdb[4] = classes;
    m_packet.cdb[8] = len;
    m_packet.cdb_len = 12;
    m_packet.cdb[1] = 1;
    m_packet.protocol = 1;
    m_packet.dma_read = 1;
    m_packet.buf = buf;
    m_packet.len = len;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::mode_select(void *buf, u32 len)
{
    clear_cdb();
    m_packet.buf = buf;
    m_packet.cdb[8] = len;
    m_packet.len = len;
    m_packet.cdb[0] = 0x55;
    m_packet.cdb_len = 12;
    m_packet.protocol = 2;
    m_packet.dma_read = 0;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::read_toc(atapi_toc_format f, void *buf, u32 len)
{
    clear_all();
    memset_stub(buf, 0, len);
    m_packet.cdb[0] = 0x43;
    m_packet.cdb[1] = f.msf != 0 ? 2 : 0;
    m_packet.cdb[2] = f.format & 0xF;
    m_packet.cdb[6] = f.track;
    m_packet.cdb[7] = len >> 8;
    m_packet.cdb[8] = len;
    m_packet.cdb_len = 12;
    m_packet.protocol = 1;
    m_packet.dma_read = 1;
    m_packet.buf = buf;
    m_packet.len = len;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::write12(void *buf, u64 lba, u16 count, u32 size)
{
    clear_cdb();
    m_packet.cdb[2] = lba >> 24;
    m_packet.cdb[0] = 0xAA;
    m_packet.cdb[3] = lba >> 16;
    m_packet.cdb[6] = count >> 24;
    m_packet.cdb[7] = count >> 16;
    m_packet.buf = buf;
    m_packet.cdb[4] = lba >> 8;
    m_packet.cdb[5] = lba;
    m_packet.cdb[8] = count >> 8;
    m_packet.cdb[9] = count;
    m_packet.cdb_len = 12;
    m_packet.protocol = 3;
    m_packet.dma_read = 0;
    m_packet.len = count * size;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::read12(void *buf, u64 lba, u16 count, u32 size)
{
    clear_cdb();
    m_packet.cdb[2] = lba >> 24;
    m_packet.cdb[0] = 0xA8;
    m_packet.cdb[3] = lba >> 16;
    m_packet.cdb[4] = lba >> 8;
    m_packet.cdb[6] = count >> 24;
    m_packet.cdb[7] = count >> 16;
    m_packet.buf = buf;
    m_packet.cdb[5] = lba;
    m_packet.cdb[8] = count >> 8;
    m_packet.cdb[9] = count;
    m_packet.cdb_len = 12;
    m_packet.protocol = 3;
    m_packet.dma_read = 1;
    m_packet.len = count * size;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

u32 atapi_command::start_stop(u32 load, u32 start, u32 power)
{
    clear_cdb();
    m_packet.cdb[0] = 0x1B;
    m_packet.cdb[4] = ((power & 0xF) << 4) | ((load & 1) << 1) | (start & 1);
    m_packet.cdb_len = 12;
    m_packet.protocol = 0;
    m_packet.len = 0;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

int atapi_command::request_sense(void *buf)
{
    clear_cdb();
    m_packet.buf = buf;
    m_packet.protocol = 1;
    m_packet.cdb[0] = 3;
    m_packet.cdb[4] = 18;
    m_packet.cdb_len = 12;
    m_packet.dma_read = 1;
    m_packet.len = 18;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

int atapi_command::send_command(void *buf, atapi_request *r)
{
    clear_all();
    memcpy_stub(m_packet.cdb, r, r->cdb_len);
    m_packet.cdb_len = r->cdb_len;
    m_packet.buf = buf;
    m_packet.protocol = r->protocol;
    m_packet.dma_read = r->dma_read;
    m_packet.len = r->count * r->size;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

long atapi_command::read_cd(void *buf, atapi_read_cd a, atapi_read_cd_flags f, u32 size)
{
    clear_cdb();
    m_packet.cdb[0] = 0xBE;
    m_packet.cdb[1] = a.type;
    m_packet.cdb_len = 12;
    m_packet.cdb[2] = a.lba[0];
    m_packet.cdb[3] = a.lba[1];
    m_packet.cdb[4] = a.lba[2];
    m_packet.cdb[5] = a.lba[3];
    m_packet.cdb[6] = a.len[0];
    m_packet.cdb[7] = a.len[1];
    m_packet.cdb[8] = a.len[2];
    m_packet.cdb[9] = f.flags[0];
    m_packet.cdb[10] = f.flags[1];
    m_packet.buf = buf;
    m_packet.protocol = 3;
    m_packet.dma_read = 1;
    m_packet.len = (a.len[2] + ((u16)((a.len[0] << 8) + a.len[1]) << 8)) * size;
    return m_tp->send_packet(m_drive->target, &m_packet);
}

sb_patac::sb_patac(ioif *bus, int port, ata_port *owner)
{
    m_bus = bus;
    m_port = port;
    m_owner = owner;
    m_dma_regs = 0;
    m_ctrl_regs = 0;
    m_ata_regs = 0;
    m_prd_region = 0;
    m_irq = 0;
    m_media_irq = 0;
    m_acte_timer = 0;
    m_cmd_timer = 0;
    m_timer = 0;
    m_gpio = 0;
    m_gpio2 = 0;
}

u32 sb_patac::take_interrupt_status()
{
    volatile u32 *r = patac_reg(m_ata_regs, SCC_DMA_INTMASK);
    u32 v = *r;
    *r = 0;
    patac_eieio();
    return v;
}

u32 sb_patac::media_status(int bit)
{
    u32 v;
    if (m_owner->m_gpio2)
        v = (*patac_reg(((iosys_mapped_region **)m_gpio2)[4], 1284) >> bit) & 1;
    else
        v = (*patac_reg(((iosys_mapped_region **)m_gpio)[6], 0xFF504) >> bit) & 1;
    return v;
}

void sb_patac::flush()
{
    patac_eieio();
    (void)*patac_reg(m_ata_regs, 28);
    patac_eieio();
}

void sb_patac::write_device_control(u32 v)
{
    *patac_reg(m_ata_regs, SCC_ATA_ALTSTATUS) = v;
}

u8 sb_patac::read_error()
{
    return *patac_reg(m_ata_regs, SCC_ATA_ERR);
}

u8 sb_patac::read_device()
{
    return *patac_reg(m_ata_regs, SCC_ATA_DEVICE);
}

u8 sb_patac::read_status()
{
    return *patac_reg(m_ata_regs, SCC_ATA_STATUS);
}

u8 sb_patac::read_alt_status()
{
    return *patac_reg(m_ata_regs, SCC_ATA_ALTSTATUS);
}

extern const u8 g_patac_pio_timing[];

void sb_patac::set_pio_timing(int mode)
{
    u64 base = m_ctrl_regs->m_ea;
    const u8 *t = g_patac_pio_timing;
    u8 active = t[mode];
    u8 recovery = t[mode + 10];
    u8 setup = t[mode + 5];
    *patac_reg(base, 0) = (active << 16) | setup;
    *patac_reg(base, 4) = recovery;
    patac_eieio();
}
