#define PATAC_DRIVER_UNIT
#define ATA_SENSE_UNIT
#define ATA_DONE_PENDING_BOOL
#include "iosys_patac.h"
#include "encdec_device.h"
#include "cellos_std.h"
#include "console.h"

struct ata_request {
    u16 feature;
    u16 count;
    u16 lba_low;
    u16 lba_mid;
    u16 lba_high;
    u8 device;
    u8 command;
    u32 lba48;
    u32 protocol;
    u32 dma_read;
    u32 len;
};

struct ata_feature_regs {
    u16 feature;
    u16 count;
    u16 lba_low;
    u16 lba_mid;
    u16 lba_high;
};

class ata_command {
public:
    int set_drive(u32 drive);
    int get_drive();
    int send(void *buf, const ata_request *r);
    u32 write_sectors(void *buf, u64 lba, u32 count);
    u32 write_dma(void *buf, u64 lba, u32 count);
    int standby_immediate();
    int smart_enable();
    int smart_save_attributes();
    int set_features(ata_feature_regs f);
    u32 read_sectors(void *buf, u64 lba, u32 count);
    u32 read_dma(void *buf, u64 lba, u32 count);
    u32 identify_packet_device(void *buf, u32 len);
    u32 identify_device(void *buf, u32 len);
    int flush_cache_ext();
    int flush_cache();
    u32 write_dma_ext(void *buf, u64 lba, u32 count);
    u32 read_dma_ext(void *buf, u64 lba, u32 count);

    int run() { return m_tp->ata_command(m_target, &m_tf, &m_regs); }

    pata_tp *m_tp;
    ata_taskfile m_tf;
    ata_regs m_regs;
    atapi_target m_target;
};

int ata_command::set_drive(u32 drive)
{
    int rc = -2;
    if (drive <= 2) {
        rc = 0;
        m_target.drive = drive;
    }
    return rc;
}

int ata_command::get_drive()
{
    return (signed char)m_target.drive;
}

int ata_command::send(void *buf, const ata_request *r)
{
    m_tf.feature = r->feature;
    m_tf.count = r->count;
    m_tf.lba_low = r->lba_low;
    m_tf.lba_mid = r->lba_mid;
    m_tf.lba_high = r->lba_high;
    m_tf.device = r->device;
    m_tf.command = r->command;
    m_tf.buf = buf;
    m_tf.lba48 = r->lba48;
    m_tf.protocol = r->protocol;
    m_tf.dma_read = r->dma_read;
    m_tf.len = r->len;
    return run();
}

u32 ata_command::write_sectors(void *buf, u64 lba, u32 count)
{
    m_tf.feature = 0;
    m_tf.lba_low = lba & 0xFF;
    m_tf.lba_mid = (lba >> 8) & 0xFF;
    m_tf.lba_high = (lba >> 16) & 0xFF;
    m_tf.buf = buf;
    m_tf.device = ((lba >> 24) & 0xF) | 0x40;
    m_tf.command = 0x30;
    m_tf.protocol = 2;
    m_tf.lba48 = 0;
    m_tf.dma_read = 0;
    m_tf.count = count;
    m_tf.len = count << 9;
    return run();
}

u32 ata_command::write_dma(void *buf, u64 lba, u32 count)
{
    m_tf.feature = 0;
    m_tf.lba_low = lba & 0xFF;
    m_tf.lba_mid = (lba >> 8) & 0xFF;
    m_tf.lba_high = (lba >> 16) & 0xFF;
    m_tf.buf = buf;
    m_tf.device = ((lba >> 24) & 0xF) | 0x40;
    m_tf.command = 0xCA;
    m_tf.protocol = 3;
    m_tf.lba48 = 0;
    m_tf.dma_read = 0;
    m_tf.count = count;
    m_tf.len = count << 9;
    return run();
}

int ata_command::standby_immediate()
{
    m_tf.command = 0xE0;
    m_tf.feature = 0;
    m_tf.count = 0;
    m_tf.lba_low = 0;
    m_tf.lba_mid = 0;
    m_tf.lba_high = 0;
    m_tf.device = 0;
    m_tf.lba48 = 0;
    m_tf.protocol = 0;
    return run();
}

int ata_command::smart_enable()
{
    m_tf.feature = 0xD8;
    m_tf.lba_mid = 0x4F;
    m_tf.lba_high = 0xC2;
    m_tf.command = 0xB0;
    m_tf.count = 0;
    m_tf.lba_low = 0;
    m_tf.device = 0;
    m_tf.lba48 = 0;
    m_tf.protocol = 0;
    return run();
}

int ata_command::smart_save_attributes()
{
    m_tf.feature = 0xD3;
    m_tf.lba_mid = 0x4F;
    m_tf.lba_high = 0xC2;
    m_tf.command = 0xB0;
    m_tf.count = 0;
    m_tf.lba_low = 0;
    m_tf.device = 0;
    m_tf.lba48 = 0;
    m_tf.protocol = 0;
    return run();
}

int ata_command::set_features(ata_feature_regs f)
{
    m_tf.feature = f.feature;
    m_tf.device = 0;
    m_tf.lba48 = 0;
    m_tf.protocol = 0;
    m_tf.command = 0xEF;
    m_tf.count = f.count;
    m_tf.lba_low = f.lba_low;
    m_tf.lba_mid = f.lba_mid;
    m_tf.lba_high = f.lba_high;
    return run();
}

u32 ata_command::read_sectors(void *buf, u64 lba, u32 count)
{
    m_tf.feature = 0;
    m_tf.lba_low = lba & 0xFF;
    m_tf.lba_mid = (lba >> 8) & 0xFF;
    m_tf.lba_high = (lba >> 16) & 0xFF;
    m_tf.buf = buf;
    m_tf.device = ((lba >> 24) & 0xF) | 0x40;
    m_tf.command = 0x20;
    m_tf.lba48 = 0;
    m_tf.protocol = 1;
    m_tf.dma_read = 1;
    m_tf.count = count;
    m_tf.len = count << 9;
    return run();
}

u32 ata_command::read_dma(void *buf, u64 lba, u32 count)
{
    m_tf.feature = 0;
    m_tf.lba_low = lba & 0xFF;
    m_tf.lba_mid = (lba >> 8) & 0xFF;
    m_tf.lba_high = (lba >> 16) & 0xFF;
    m_tf.command = 0xC8;
    m_tf.buf = buf;
    m_tf.device = ((lba >> 24) & 0xF) | 0x40;
    m_tf.lba48 = 0;
    m_tf.protocol = 3;
    m_tf.dma_read = 1;
    m_tf.count = count;
    m_tf.len = count << 9;
    return run();
}

u32 ata_command::identify_packet_device(void *buf, u32 len)
{
    m_tf.feature = 0;
    m_tf.buf = buf;
    m_tf.len = len;
    m_tf.count = 0;
    m_tf.lba_low = 0;
    m_tf.lba_mid = 0;
    m_tf.lba_high = 0;
    m_tf.command = 0xA1;
    m_tf.device = 0;
    m_tf.lba48 = 0;
    m_tf.protocol = 1;
    m_tf.dma_read = 1;
    return run();
}

u32 ata_command::identify_device(void *buf, u32 len)
{
    m_tf.buf = buf;
    m_tf.len = len;
    m_tf.command = 0xEC;
    m_tf.feature = 0;
    m_tf.count = 0;
    m_tf.lba_low = 0;
    m_tf.lba_mid = 0;
    m_tf.lba_high = 0;
    m_tf.device = 0;
    m_tf.lba48 = 0;
    m_tf.protocol = 1;
    m_tf.dma_read = 1;
    return run();
}

int ata_command::flush_cache_ext()
{
    m_tf.command = 0xEA;
    m_tf.lba48 = 1;
    m_tf.feature = 0;
    m_tf.count = 0;
    m_tf.lba_low = 0;
    m_tf.lba_mid = 0;
    m_tf.lba_high = 0;
    m_tf.device = 0;
    m_tf.protocol = 0;
    return run();
}

int ata_command::flush_cache()
{
    m_tf.command = 0xE7;
    m_tf.feature = 0;
    m_tf.count = 0;
    m_tf.lba_low = 0;
    m_tf.lba_mid = 0;
    m_tf.lba_high = 0;
    m_tf.device = 0;
    m_tf.lba48 = 0;
    m_tf.protocol = 0;
    return run();
}

u32 ata_command::write_dma_ext(void *buf, u64 lba, u32 count)
{
    m_tf.buf = buf;
    m_tf.lba_low = ((lba >> 16) & 0xFF00) | (lba & 0xFF);
    m_tf.lba_mid = ((lba >> 24) & 0xFF00) | ((lba >> 8) & 0xFF);
    m_tf.lba_high = ((lba >> 32) & 0xFF00) | ((lba >> 16) & 0xFF);
    m_tf.feature = 0;
    m_tf.count = count;
    m_tf.device = 0x40;
    m_tf.command = 0x35;
    m_tf.lba48 = 1;
    m_tf.protocol = 3;
    m_tf.len = count << 9;
    m_tf.dma_read = 0;
    return run();
}

u32 ata_command::read_dma_ext(void *buf, u64 lba, u32 count)
{
    m_tf.count = count;
    m_tf.feature = 0;
    m_tf.command = 0x25;
    m_tf.buf = buf;
    m_tf.device = 0x40;
    m_tf.lba48 = 1;
    m_tf.len = count << 9;
    m_tf.lba_low = ((lba >> 16) & 0xFF00) | (lba & 0xFF);
    m_tf.lba_mid = ((lba >> 24) & 0xFF00) | ((lba >> 8) & 0xFF);
    m_tf.lba_high = ((lba >> 32) & 0xFF00) | ((lba >> 16) & 0xFF);
    m_tf.protocol = 3;
    m_tf.dma_read = 1;
    return run();
}

void ata_complete(void *, volatile ata_port *port)
{
    if (port->m_media_cb != 0)
        port->m_media_cb(port->m_media_arg);
}

int ata_udma_mode(void *, u8 mask)
{
    int mode = 6;
    if ((mask & 0x40) == 0) {
        mode = 5;
        if ((mask & 0x20) == 0) {
            mode = 4;
            if ((mask & 0x10) == 0) {
                mode = 3;
                if ((mask & 8) == 0) {
                    mode = 2;
                    if ((mask & 4) == 0)
                        mode = (mask & 2) != 0;
                }
            }
        }
    }
    return mode;
}

struct ata_reply {
    char pad0[0x64];
    int m_status;
    char pad68[0x1B0 - 0x68];
    u32 *m_out[3];
    char pad1c8[4];
    u8 m_data[2];
    char pad1ce[2];
};

int ata_reply_mode(ata_reply *r)
{
    u32 *(&out)[3] = r->m_out;
    u8 (&d)[2] = r->m_data;
    if (r->m_status == 0) {
        *out[0] = d[0] & 0xF;
        *out[1] = (d[1] & 2) != 0;
        *out[2] = d[1] & 1;
    }
    return 1;
}

int ata_reply_word(ata_reply *r)
{
    if (r->m_status == 0) {
        u8 *p = (u8 *)&r->m_out[1];
        *r->m_out[0] = (p[6] << 8) | p[7];
    }
    return 1;
}

class event_queue {
public:
    void send(int type, u8 size, u64 w0, u64 w1, u64 w2, u64 w3);
};
extern event_queue *g_event_queue;

static inline void post_event(int type, u8 size, u64 w0, u64 w1, u64 w2, u64 w3)
{
    event_queue *q = g_event_queue;
    if (__builtin_expect(q != 0, 0))
        q->send(type, size, w0, w1, w2, w3);
}

static inline void ata_end_command(ata_port *p, int status)
{
    p->m_kind = 0;
    p->m_phase = 0;
    p->m_state = 1;
    if (p->m_done != 0) {
        p->m_done_pending = 1;
        p->m_result = status;
    }
}

static inline void ata_call_done(volatile ata_port *p)
{
    if (p->m_done_pending) {
        p->m_done_pending = 0;
        p->m_done(p->m_done_arg, p->m_result);
    }
}

static inline void ata_log_error(volatile ata_port *p, bool reply = false)
{
    u64 lba;
    if (p->m_last_tf.lba48)
        lba = (((u64)p->m_last_tf.lba_high << 32) & 0xFF0000000000)
            | (((u64)p->m_last_tf.lba_mid << 24) & 0xFF00000000)
            | (((u64)p->m_last_tf.lba_low << 16) & 0xFF000000)
            | (((u64)p->m_last_tf.lba_high << 16) & 0xFF0000)
            | (((u64)p->m_last_tf.lba_mid << 8) & 0xFF00)
            | ((u64)p->m_last_tf.lba_low & 0xFF);
    else
        lba = (((u64)p->m_last_tf.lba_high << 16) & 0xFFFF0000)
            | (((u64)p->m_last_tf.lba_mid << 8) & 0xFFFF00)
            | p->m_last_tf.lba_low;
    p->m_xfer_status = lba;
    p->m_xfer_pending = p->m_last_tf.count;
    p->m_xfer_done = p->m_last_tf.command;
    p->m_xfer_count = p->m_status_reg;
    p->m_xfer_error = p->m_error_reg;
    u64 port = p->m_owner->m_index;
    if (reply)
        (void)p->m_status;
    post_event(226, 24,
               (port << 56) | ((u64)(p->m_status_reg & 0xFF) << 48)
                   | ((u64)(p->m_error_reg & 0xFF) << 40) | ((u64)p->m_last_tf.command << 32)
                   | ((u32)p->m_last_tf.device << 24) | ((u32)p->m_last_tf.lba48 << 16)
                   | (u16)(p->m_last_tf.protocol << 8),
               ((u64)p->m_last_tf.feature << 48) | ((u64)p->m_last_tf.count << 32)
                   | ((u32)p->m_last_tf.lba_low << 16) | p->m_last_tf.lba_mid,
               ((u64)p->m_last_tf.lba_high << 48) | ((u64)(p->m_interrupts & 0xFF) << 40), 0);
}

int pata_port::read_error(u8 drive, u8 *error)
{
    if ((signed char)m_ata_cmd->get_drive() != drive)
        return 0x2020000;
    *error = m_patac->read_error();
    return 0;
}

u32 pata_port::read_write_crypt(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr,
                                u64 lpar, u32 flags, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata.m_kind = 1;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_reply = 0;
        m_ata.m_lpar = lpar;
        if (m_encdec->test_mode() != 0) {
            rc = 0x2050000;
            goto failed;
        }
        m_ata_cmd->set_drive(drive);
        u64 sb;
        if (m_patac->dma_buffer(addr, m_ata.m_lpar, count * sector_size, &sb) != 0) {
            rc = 0x2050000;
            goto failed;
        }
        m_ata.m_start = start;
        m_ata.m_count = count;
        m_ata.m_flags = flags;
        m_ata.m_done_count = 0;
        m_ata.m_block_size = sector_size;
        m_ata.m_chunk = count > 64 ? 64 : count;
        m_ata.m_buf = addr;
        m_ata.m_poll = 0;
        m_ata.m_phase = 0;
        m_ata.m_bounce_half = 0;
        m_ata.m_crypt_block = (start - m_ata.m_part_start[drive]) >> 2;
        m_ata.m_crypt.enc_or_dec = 0;
        m_ata.m_crypt.usr_addr = m_ata.m_buf;
        m_ata.m_crypt.usr_offset = 0;
        m_ata.m_crypt.usr_lpar = m_ata.m_lpar;
        m_ata.m_crypt.dsc_addr = m_ata.m_buf;
        m_ata.m_crypt.dsc_offset = 0;
        m_ata.m_crypt.dsc_lpar = m_ata.m_lpar;
        m_ata.m_crypt.ss_io_count = 0;
        m_ata.m_crypt.lbn = m_ata.m_crypt_block;
        m_ata.m_crypt.num = m_ata.m_chunk >> 2;
        m_ata.m_crypt.secsize = 2048;
        m_ata.m_crypt.key = 0;
        m_ata.m_crypt.result = 0;
        m_ata.m_crypt.kind = 0;
        m_ata.m_crypt.xts = 0;
        m_ata.m_sb = sb;
        if ((flags & 8) == 0) {
            m_ata.m_cmd = 16;
            m_patac->set_current_buffer(m_ata.m_buf, sb);
            m_ata.m_crypt.enc_or_dec = flags & 8;
            rc = m_ata_cmd->read_dma_ext((void *)addr, start, (u16)m_ata.m_chunk);
            if (rc == 0)
                return 0;
        failed:
            m_ata.m_kind = 0;
            m_ata.m_phase = 0;
            m_ata.m_state = 1;
        } else {
            rc = 0;
        }
    }
    return rc;
}

u32 pata_port::read_write12(u64 start, u32 count, u32 sector_size, u64 addr, u32 flags)
{
    u64 sb;
    u32 rc = 0x2050000;
    if (m_patac->dma_buffer(addr, m_ata.m_lpar, count * sector_size, &sb) != 0)
        return rc;
    m_ata.m_start = start;
    m_ata.m_count = count;
    m_ata.m_flags = flags;
    m_ata.m_buf = addr;
    m_ata.m_done_count = 0;
    m_ata.m_chunk = count;
    m_ata.m_block_size = sector_size;
    m_ata.m_poll = 0;
    m_patac->set_current_buffer(addr, sb);
    m_ata.m_sb = sb;
    if (flags & 8UL) {
        m_ata.m_cmd = 3;
        do {
            rc = m_atapi->write12((void *)addr, start, count, sector_size);
            if (__builtin_expect(rc == 0, 1))
                break;
            if (__builtin_expect(m_ata.m_atapi_dma, 0)) {
                if (++m_ata.m_poll > 2)
                    return rc;
            } else if (m_ata.m_poll > 2) {
                return rc;
            }
        } while (m_ata.m_atapi_dma);
    } else {
        m_ata.m_cmd = 1;
        do {
            rc = m_atapi->read12((void *)addr, start, (u16)count, sector_size);
            if (rc == 0)
                break;
            if (__builtin_expect(m_ata.m_atapi_dma, 0)) {
                if (++m_ata.m_poll > 2)
                    return rc;
            } else if (m_ata.m_poll > 2) {
                return rc;
            }
        } while (m_ata.m_atapi_dma);
    }
    return rc;
}

u32 pata_port::read12_crypt(u64 start, u32 count, u32 sector_size, u64 addr, u32 flags)
{
    u64 sb;
    if (m_patac->dma_buffer(addr, m_ata.m_lpar, sector_size * count, &sb) != 0)
        return 0x2050000;
    m_ata.m_kind = 2;
    m_ata.m_start = start;
    m_ata.m_count = count;
    m_ata.m_flags = flags;
    m_ata.m_done_count = 0;
    m_ata.m_block_size = sector_size;
    m_ata.m_chunk = count > 64 ? 64 : count;
    m_ata.m_buf = addr;
    m_ata.m_poll = 0;
    m_ata.m_phase = 0;
    m_ata.m_crypt.enc_or_dec = 0;
    m_ata.m_crypt.usr_offset = 0;
    m_ata.m_crypt.dsc_offset = 0;
    m_ata.m_crypt.ss_io_count = 0;
    m_ata.m_crypt.xts = 0;
    m_ata.m_crypt.lbn = start;
    m_ata.m_crypt.num = m_ata.m_chunk;
    m_ata.m_crypt.secsize = sector_size;
    m_ata.m_crypt.key = 0;
    m_ata.m_crypt.result = 0;
    m_ata.m_crypt.kind = 0;
    m_ata.m_cmd = 7;
    m_ata.m_sb = sb;
    m_patac->set_current_buffer(m_ata.m_buf, sb);
    m_ata.m_crypt.usr_addr = m_ata.m_buf;
    m_ata.m_crypt.dsc_addr = m_ata.m_buf;
    m_ata.m_crypt.usr_lpar = m_ata.m_lpar;
    m_ata.m_crypt.dsc_lpar = m_ata.m_lpar;
    u32 result = 0;
    for (;;) {
        u32 rc = m_atapi->read12((void *)m_ata.m_buf, start, m_ata.m_chunk, m_ata.m_block_size);
        if (rc == 0)
            break;
        if (m_ata.m_atapi_dma)
            m_ata.m_poll++;
        if (m_ata.m_poll > 2 || !m_ata.m_atapi_dma) {
            result = rc;
            break;
        }
    }
    return result;
}

struct id_serial { char c[20]; };
struct id_model { char c[40]; };
struct id_firmware { char c[8]; };

void pata_port::set_id_strings(u8 drive, const char *serial, const char *model,
                               const char *firmware)
{
    if (drive <= 1) {
        *(id_serial *)m_ata.m_id_serial[drive] = *(const id_serial *)serial;
        *(id_model *)m_ata.m_id_product[drive] = *(const id_model *)model;
        *(id_firmware *)m_ata.m_id_firmware[drive] = *(const id_firmware *)firmware;
    }
}

void pata_port::print(const char *s)
{
    m_patac->print(s);
}

void pata_port::print_num(u64 v, u32 digits, u32 base)
{
    m_patac->print_num(v, digits, base);
}

void pata_port::set_pio_timing(int mode)
{
    m_patac->set_pio_timing(mode);
}

static inline void ata_prepare(pata_port *p, int kind, int count, u64 buf, int block_size,
                               int cmd, bool (*reply)(ata_port *), ata_callback cb, void *arg)
{
    p->m_ata.m_kind = kind;
    p->m_ata.m_count = count;
    p->m_ata.m_buf = buf;
    p->m_ata.m_sb = 0;
    p->m_ata.m_offset = 0;
    p->m_ata.m_block_size = block_size;
    p->m_ata.m_cmd = cmd;
    p->m_ata.m_reply = reply;
    p->m_ata.m_done = cb;
    p->m_ata.m_done_arg = arg;
}

static inline void ata_prepare_in(pata_port *p, int kind, int count, u64 buf, int block_size,
                                  bool (*reply)(ata_port *), ata_callback cb, void *arg)
{
    p->m_ata.m_kind = kind;
    p->m_ata.m_count = count;
    p->m_ata.m_buf = buf;
    p->m_ata.m_sb = 0;
    p->m_ata.m_offset = 0;
    p->m_ata.m_block_size = block_size;
    p->m_ata.m_cmd = 2;
    p->m_ata.m_mapped = 1;
    p->m_ata.m_reply = reply;
    p->m_ata.m_done = cb;
    p->m_ata.m_done_arg = arg;
}

bool ata_reply_none(ata_port *p);
bool ata_reply_status(ata_port *p);

u32 pata_port::get_media_event(u8 drive, u32 *a, u32 *b, u32 *c, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare_in(this, 2, 1, (u64)&m_ata.m_out[3], 8,
                       (bool (*)(ata_port *))ata_reply_mode, cb, arg);
        u32 *(&out)[4] = const_cast<u32 *(&)[4]>(m_ata.m_out);
        out[1] = b;
        out[2] = c;
        out[0] = a;
        *c = 0;
        *b = 0;
        *a = 0;
        rc = m_atapi->get_event_status(16, (void *)m_ata.m_buf, 8);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::shutdown()
{
    m_ata.m_patac->take_interrupt_status();
    m_ata.m_cancel = 1;
    if (m_ata.m_busy) {
        patac_lwsync();
        while (m_ata.m_busy) {
            patac_udelay(m_ata.m_tb_clk, 16000);
            patac_lwsync();
        }
    }
    return 0;
}

int pata_port::flush_cache_ext(u8 drive, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        m_ata_cmd->set_drive(drive);
        rc = m_ata_cmd->flush_cache_ext();
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::flush_cache(u8 drive, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        m_ata_cmd->set_drive(drive);
        rc = m_ata_cmd->flush_cache();
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::set_write_cache(u8 drive, int enable, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_feature_regs f;
        f.feature = enable ? 2 : 0x82;
        f.count = 0;
        f.lba_low = 0;
        f.lba_mid = 0;
        f.lba_high = 0;
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        rc = m_ata_cmd->set_features(f);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::identify_packet(u8 drive, void *buf, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare_in(this, 1, 1, (u64)buf, 512, ata_reply_none, cb, arg);
        rc = m_ata_cmd->identify_packet_device(buf, 512);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::identify(u8 drive, void *buf, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare_in(this, 1, 1, (u64)buf, 512, ata_reply_none, cb, arg);
        rc = m_ata_cmd->identify_device(buf, 512);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::set_pio_mode(u8 drive, u32 mode, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        u16 xfer = 10;
        switch (mode) {
        case 1: xfer = 9; break;
        case 2: break;
        case 3: xfer = 11; break;
        case 4: xfer = 12; break;
        default: xfer = 8; break;
        }
        m_ata_cmd->set_drive(drive);
        ata_feature_regs f;
        f.feature = 3;
        f.count = xfer;
        f.lba_low = 0;
        f.lba_mid = 0;
        f.lba_high = 0;
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        rc = m_ata_cmd->set_features(f);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::set_transfer_mode(u8 drive, u32 mode, int sata, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        u8 udma;
        u16 xfer;
        switch (mode) {
        case 1: udma = 1; xfer = 65; break;
        case 2: udma = 2; xfer = 66; break;
        case 3: udma = 3; xfer = 67; break;
        case 4: udma = 4; xfer = 68; break;
        case 5: udma = 5; xfer = 69; break;
        case 6: udma = 6; xfer = 70; break;
        default: udma = 0; xfer = 64; break;
        }
        if (sata != 0)
            m_patac->set_udma_mode(drive, 6);
        else
            m_patac->set_udma_mode(drive, udma);
        m_ata_cmd->set_drive(drive);
        ata_feature_regs f;
        f.feature = 3;
        f.count = xfer;
        f.lba_low = 0;
        f.lba_mid = 0;
        f.lba_high = 0;
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        rc = m_ata_cmd->set_features(f);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

void pata_port::set_media_callback(void (*cb)(void *arg), void *arg)
{
    spin_lock::guard g(&m_lock);
    m_ata.m_media_cb = cb;
    m_ata.m_media_arg = arg;
}

u32 pata_port::start_stop(u8 drive, u32 a, u32 b, u32 c, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        m_ata.m_kind = 2;
        m_ata.m_cmd = 11;
        m_ata.m_reply = ata_reply_none;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        rc = m_atapi->start_stop(a, b, c);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::read_cd(u8 drive, atapi_read_cd cmd, atapi_read_cd_flags flags, u32 sector_size,
                       u64 addr, u64 lpar, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata.m_kind = 2;
        m_ata.m_reply = 0;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_cmd = 12;
        m_ata.m_count = cmd.len[2] + (((cmd.len[0] << 8) + cmd.len[1]) << 8);
        m_ata.m_block_size = sector_size;
        m_ata.m_buf = addr;
        m_ata.m_offset = 0;
        m_ata.m_lpar = lpar;
        if (m_encdec->test_mode() != 0) {
            m_ata.m_state = 1;
            return 0x2000000;
        }
        u64 sb;
        rc = 0x2050000;
        if (m_patac->dma_buffer(addr, lpar, sector_size * m_ata.m_count, &sb) == 0) {
            m_patac->set_current_buffer(addr, sb);
            m_ata_cmd->set_drive(drive);
            int r = m_atapi->read_cd((void *)addr, cmd, flags, sector_size);
            rc = 0;
            if (r == 0)
                return rc;
            rc = r | 0x2000000;
        }
        m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::set_partition(u8 drive, u64 start, u64 end)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        rc = 0;
        m_ata.m_part_start[drive] = start;
        m_ata.m_part_end[drive] = end;
    }
    return rc & 0x2000000;
}

u32 pata_port::read(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr, u64 lpar,
                    u32 flags, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata.m_kind = 2;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_reply = 0;
        m_ata.m_lpar = lpar;
        if (m_encdec->test_mode() != 0) {
            rc = 0x2050000;
        } else {
            m_ata_cmd->set_drive(drive);
            if (flags & 4)
                rc = read12_crypt(start, count, sector_size, addr, flags);
            else
                rc = read_write12(start, count, sector_size, addr, flags);
            if (rc == 0)
                return rc;
        }
        m_ata.m_kind = 0;
        m_ata.m_phase = 0;
        m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::verify(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr, u64 lpar,
                      u32 flags, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata.m_kind = 1;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_reply = 0;
        m_ata.m_lpar = lpar;
        u64 sb;
        if ((lpar == 0) | m_encdec->test_mode()) {
            rc = 0x2050000;
        } else {
            m_ata_cmd->set_drive(drive);
            if (m_patac->dma_buffer(addr, lpar, count * sector_size, &sb) != 0) {
                rc = 0x2050000;
            } else {
                m_ata.m_start = start;
                m_ata.m_count = count;
                m_ata.m_flags = flags;
                m_ata.m_ext = 0;
                m_ata.m_buf = sb;
                m_ata.m_done_count = 0;
                m_ata.m_block_size = sector_size;
                m_ata.m_poll = 0;
                m_ata.m_offset = 0;
                m_ata.m_chunk = count > 64 ? 64 : count;
                m_ata.m_reply = 0;
                m_ata.m_sb = sb;
                if (flags & 8) {
                    m_ata.m_cmd = 18;
                    m_ata.m_mapped = 0;
                    m_ata.m_translated = 1;
                    rc = m_ata_cmd->write_sectors((void *)sb, start, (u16)m_ata.m_chunk);
                } else {
                    m_ata.m_cmd = 17;
                    m_ata.m_mapped = 0;
                    m_ata.m_translated = 1;
                    rc = m_ata_cmd->read_sectors((void *)sb, start, (u16)m_ata.m_chunk);
                }
                if (rc == 0)
                    return rc;
            }
        }
        m_ata.m_kind = 0;
        m_ata.m_phase = 0;
        m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::standby_immediate(u8 drive, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        m_ata_cmd->set_drive(drive);
        rc = m_ata_cmd->standby_immediate();
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::smart_enable(u8 drive, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        m_ata_cmd->set_drive(drive);
        rc = m_ata_cmd->smart_enable();
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::smart_save_attributes(u8 drive, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare(this, 1, 0, 0, 0, 11, ata_reply_none, cb, arg);
        m_ata_cmd->set_drive(drive);
        rc = m_ata_cmd->smart_save_attributes();
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

static inline int protocol_cmd(u32 protocol)
{
    if (protocol == 3)
        return 12;
    if (protocol == 1)
        return 13;
    return protocol == 2 ? 14 : 15;
}

int pata_port::taskfile(u8 drive, u64 addr, u64 lpar, void *tf, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        ata_request *r = (ata_request *)tf;
        m_ata.m_state = 0;
        if ((r->len == 0 || (r->len & 0x1FF) != 0) && r->protocol - 1 <= 1) {
            m_ata.m_state = 1;
            return 0x2050000;
        }
        m_ata.m_reply = ata_reply_status;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_kind = 1;
        m_ata.m_cmd = protocol_cmd(r->protocol);
        m_ata.m_out[0] = (u32 *)r;
        m_ata.m_count = r->len >> 9;
        m_ata.m_block_size = 512;
        m_ata.m_buf = addr;
        m_ata.m_offset = 0;
        m_ata.m_lpar = lpar;
        m_ata.m_mapped = 0;
        m_ata.m_translated = 1;
        u64 sb;
        if (r->protocol == 3) {
            if (m_encdec->test_mode() != 0
                || m_patac->dma_buffer(addr, lpar, r->len, &sb) != 0)
                goto failed;
            m_patac->set_current_buffer(addr, sb);
        } else if (r->protocol - 1 <= 1) {
            if (m_patac->dma_buffer(addr, lpar, r->len, &sb) != 0)
                goto failed;
            m_ata.m_buf = sb;
        }
        m_ata_cmd->set_drive(drive);
        rc = m_ata_cmd->send((void *)addr, r);
        if (rc != 0) {
            rc |= 0x2000000;
            m_ata.m_state = 1;
        }
        return rc;
    failed:
        rc = 0x2000000;
        m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::device_type(u8 drive)
{
    spin_lock::guard g(&m_lock);
    int type = m_tp->device_type(drive);
    if (m_ata.m_crypt_check && type == 2) {
        u32 mask = m_ata.m_drive == 0 ? 8 : 2;
        if (drive != 0)
            mask >>= 1;
        switch (mask & m_encdec->key_index()) {
        case 0:
            type = 255;
            break;
        }
    }
    if (type != 255)
        m_ata.m_stopped[drive][1] = 1;
    return type;
}

int pata_port::packet(u8 drive, u64 addr, u64 lpar, void *packet, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc = 0x2000000;
    if (m_ata.m_state != 0) {
        atapi_request *r = (atapi_request *)packet;
        m_ata.m_state = 0;
        if (r->cdb_len == 0) {
            m_ata.m_state = 1;
            return 0x2050000;
        }
        m_ata.m_kind = 2;
        m_ata.m_reply = m_ata.m_auto_sense ? ata_reply_none : 0;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_cmd = protocol_cmd(r->protocol);
        m_ata.m_count = r->count;
        m_ata.m_block_size = r->size;
        m_ata.m_buf = addr;
        m_ata.m_offset = 0;
        m_ata.m_lpar = lpar;
        m_ata.m_mapped = 0;
        m_ata.m_translated = 1;
        u64 sb;
        if (r->protocol == 3) {
            if (m_encdec->test_mode() != 0
                || m_patac->dma_buffer(addr, lpar, r->count * r->size, &sb) != 0)
                goto failed;
            m_patac->set_current_buffer(addr, sb);
        } else if (r->protocol - 1 <= 1) {
            if (m_patac->dma_buffer(addr, lpar, r->count * r->size, &sb) != 0)
                goto failed;
            m_ata.m_buf = sb;
        }
        m_ata_cmd->set_drive(drive);
        rc = m_atapi->send_command((void *)addr, r);
        if (rc != 0) {
            rc |= 0x2000000;
            m_ata.m_state = 1;
        }
        return rc;
    failed:
        rc = 0x2000000;
        m_ata.m_state = 1;
    }
    return rc;
}

int pata_port::set_auto_sense(u8, u32 on, ata_callback, void *)
{
    spin_lock::guard g(&m_lock);
    m_ata.m_auto_sense = on != 0;
    return 0;
}

int pata_port::stop(u8 drive)
{
    {
        spin_lock::guard g(&m_lock);
        m_ata.m_stopped[drive][0] = 1;
        if ((u8)(m_ata.m_stopped[0][0] + m_ata.m_stopped[1][0])
            < (u8)(m_ata.m_stopped[0][1] + m_ata.m_stopped[1][1]))
            return 0;
        m_patac->release_reset();
    }
    return 0;
}

int pata_port::set_reset(u8 drive, u32 release, ata_callback, void *)
{
    spin_lock::guard g(&m_lock);
    if ((signed char)m_ata_cmd->get_drive() != drive)
        return 0x2020000;
    if (release == 0)
        m_patac->assert_reset();
    else
        m_patac->release_reset();
    return 0;
}

struct ata_error_report {
    u64 lba;
    u32 count;
    u8 command;
    u8 status;
    u8 error;
    u8 pad;
};

int pata_port::get_error_report(u8 drive, void *buf)
{
    long rc = 0x2020000;
    {
        spin_lock::guard g(&m_lock);
        if ((signed char)m_ata_cmd->get_drive() != drive)
            goto out;
        ata_error_report *r = (ata_error_report *)buf;
        r->lba = m_ata.m_xfer_status;
        r->count = m_ata.m_xfer_pending;
        r->command = m_ata.m_xfer_done;
        r->status = m_ata.m_xfer_count;
        r->error = m_ata.m_xfer_error;
        r->pad = 0;
        rc = 0;
    }
out:
    return rc;
}

int pata_port::read_error_reg(u8 drive, void *buf)
{
    spin_lock::guard g(&m_lock);
    if ((signed char)m_ata_cmd->get_drive() != drive)
        return 0x2020000;
    *(u8 *)buf = m_patac->read_error();
    return 0;
}

int pata_port::read_alt_status(u8 drive, void *buf)
{
    spin_lock::guard g(&m_lock);
    if ((signed char)m_ata_cmd->get_drive() != drive)
        return 0x2020000;
    *(u8 *)buf = m_patac->read_alt_status();
    return 0;
}

u32 pata_port::upload(u8 drive, u64 addr, u64 lpar, u32 kind, u32 step, u32 size,
                      ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    int rc;
    if (m_ata.m_state == 0)
        return 0x2000000;
    m_ata.m_state = 0;
    m_ata_cmd->set_drive(drive);
    m_ata.m_kind = 2;
    m_ata.m_count = 1;
    m_ata.m_buf = addr;
    m_ata.m_sb = 0;
    m_ata.m_offset = 0;
    m_ata.m_block_size = size;
    m_ata.m_cmd = 12;
    m_ata.m_reply = ata_reply_none;
    m_ata.m_done = cb;
    m_ata.m_done_arg = arg;
    m_ata.m_lpar = lpar;
    if (m_encdec->test_mode() != 0) {
        m_ata.m_state = 1;
        return 0x2000000;
    }
    u32 sb = m_patac->m_dev->bus_of(lpar, addr);
    if (sb == 0)
        return 0x2000000;
    m_patac->set_current_buffer(addr, sb);
    u32 page = step + 51;
    if (kind != 0)
        page = step + 57;
    rc = m_atapi->mode_sense((void *)addr, page, size);
    if (rc != 0)
        m_ata.m_state = 1;
    return rc;
}

u32 pata_port::read_toc(u8 drive, atapi_toc_format format, u64 buf, u32 size, ata_callback cb,
                        void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare_in(this, 2, 1, buf, size, ata_reply_none, cb, arg);
        memset_stub((void *)buf, 0, size);
        m_ata_cmd->set_drive(drive);
        rc = m_atapi->read_toc(format, (void *)buf, size);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::mode_select(u8 drive, int a, u32 b, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        u8 *p = m_ata.m_page;
        __builtin_memset(p, 0, 20);
        u8 *h = p + 8;
        h[0] = (h[0] & 0xC0) | 0x2E;
        h[1] = 10;
        h[4] = b >> 24;
        h[7] = b;
        h[3] = (h[3] & 0xFE) | (a != 0);
        h[5] = b >> 16;
        h[6] = b >> 8;
        m_ata.m_kind = 2;
        m_ata.m_count = 1;
        m_ata.m_buf = (u64)p;
        m_ata.m_sb = 0;
        m_ata.m_offset = 0;
        m_ata.m_block_size = 20;
        m_ata.m_cmd = 4;
        m_ata.m_mapped = 1;
        m_ata.m_reply = 0;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        rc = m_atapi->mode_select((void *)m_ata.m_buf, 20);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::get_configuration(u8 drive, u64 buf, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        ata_prepare_in(this, 2, 1, (u64)&m_ata.m_out[1], 8,
                       (bool (*)(ata_port *))ata_reply_word, cb, arg);
        *(u32 *)buf = 0;
        m_ata.m_out[0] = (u32 *)buf;
        rc = m_atapi->get_configuration(0, 0, (void *)m_ata.m_buf, 8);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::read_capacity(u8 drive, u64 buf, ata_callback cb, void *arg)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata_cmd->set_drive(drive);
        u32 *p = (u32 *)buf;
        p[0] = 0;
        p[1] = 0;
        ata_prepare_in(this, 2, 1, buf, 8, 0, cb, arg);
        rc = m_atapi->read_capacity(p);
        if (rc != 0)
            m_ata.m_state = 1;
    }
    return rc;
}

pata_port::~pata_port()
{
    if (m_atapi != 0)
        operator delete(m_atapi);
    if (m_ata_cmd != 0)
        operator delete(m_ata_cmd);
    pata_tp *tp = m_tp;
    if (tp != 0) {
        sw_timer_fini(&tp->pad8[1]);
        operator delete(tp);
    }
    if (m_patac != 0)
        delete m_patac;
}

void xfer_timeout(void *arg);

struct id_zero32 { char c[32]; };
struct id_zero16 { char c[16]; };
struct id_name { char c[8]; };

pata_port::pata_port(u32 port, encdec_device *encdec)
    : m_index(port), m_xfer_timer(xfer_timeout, &m_ata)
{
    m_encdec = encdec;
    m_atapi = 0;
    m_lock.m_word = 0;
    m_ata_cmd = 0;
    m_device_lock.m_word = 0;
    m_tp = 0;
    m_ata.m_xfer_timer = &m_xfer_timer;
    m_patac = 0;
    m_ata.m_auto_sense = 0;
    m_ata.m_media_irq = 0;
    m_ata.m_hotplug = 0;
    m_ata.m_media_cb = 0;
    m_ata.m_drive = port;
    m_ata.m_last_error = 0;
    u64 *e = (u64 *)&m_ata.m_error_packet;
    for (int i = 0; i < 6; i++)
        e[i] = 0;
    m_ata.m_done_pending = 0;
    m_ata.m_atapi_dma = 0;
    m_ata.m_interrupts = 0;
    m_ata.m_busy = 0;
    m_ata.m_cancel = 0;
    m_ata.m_part_start[1] = 0;
    m_ata.m_part_start[0] = m_ata.m_part_start[1];
    m_ata.m_part_end[1] = 0;
    m_ata.m_part_end[0] = m_ata.m_part_end[1];
    m_ata.m_translated = 1;
    m_ata.m_lba48_quirk = 1;
    m_ata.m_xfer_count = 0;
    m_ata.m_xfer_error = 0;
    m_ata.m_xfer_done = 0;
    m_ata.m_xfer_pending = 0;
    m_ata.m_xfer_status = 0;
    const char *none = "Un-initializing";
    for (u32 i = 0; i != 2; i++) {
        *(id_zero32 *)m_ata.m_id_serial[i] = id_zero32();
        *(id_name *)m_ata.m_id_serial[i] = *(const id_name *)none;
        memset_stub(m_ata.m_id_product[i], 0, 48);
        *(id_name *)m_ata.m_id_product[i] = *(const id_name *)none;
        *(id_zero16 *)m_ata.m_id_firmware[i] = id_zero16();
        m_ata.m_stopped[i][1] = 0;
        m_ata.m_stopped[i][0] = m_ata.m_stopped[i][1];
    }
    m_ioif = get_ioif();
    if (m_index != 0)
        m_patac = new (std::nothrow) sb_patac(m_ioif, 2, &m_ata);
    else
        m_patac = new (std::nothrow) sb_patac(m_ioif, 1, &m_ata);
    if (m_patac == 0)
        abend("new SB_Patac memory shortage");
    m_ata.m_patac = m_patac;
    u64 v;
    if ((u8)loader_param_get(loader_params(), "sys.hw.config", &v) && v != (u64)-1) {
        m_ata.m_media_irq = ((v >> 60) ^ 1) & 1;
        m_ata.m_hotplug = ((v >> 62) ^ 1) & 1;
        m_ata.m_no_message = (v & 0x8000) ? ((v >> 13) ^ 1) & 1 : 0;
    }
    u64 misc;
    if ((u8)loader_param_get(loader_params(), "sys.ac.misc2", &misc))
        m_ata.m_crypt_check = misc & 1;
    else
        m_ata.m_crypt_check = 0;
    u64 clk;
    if ((u8)loader_param_get(loader_params(), "be.0.tb_clk", &clk))
        m_ata.m_tb_clk = clk / 1000000;
    else
        m_ata.m_tb_clk = 16;
    m_ata.m_timing = (u32)-1;
    u64 sata;
    if ((u8)loader_param_get(loader_params(), "sys.sata.param", &sata) && (int)sata != -1) {
        u32 lo, hi;
        if (m_ata.m_drive != 0) {
            lo = (sata >> 8) & 0x1F;
            hi = sata & 0x1F;
        } else {
            lo = (sata >> 24) & 0x1F;
            hi = (sata >> 16) & 0x1F;
        }
        m_ata.m_timing = lo | (hi << 16) | 0xA0408000;
    }
    if (m_ata.m_timing == (u32)-1)
        m_ata.m_timing = m_ata.m_drive != 0 ? (m_ata.m_drive == 1 ? 0xA0578017 : 0xA0588016)
                                            : 0xA0548015;
    int rc = m_patac->initialize();
    if (rc != 0) {
        if (m_patac != 0)
            delete m_patac;
        m_patac = 0;
    } else {
        if (m_index == 1 && m_patac->m_bus->is_chip_type4()) {
            struct { u8 pad[6]; u16 code; } pc;
            if ((u8)loader_param_get(loader_params(), "sys.ac.product_code", (u64 *)&pc)
                && pc.code <= 10)
                m_ata.m_lba48_quirk = rc;
        } else {
            m_ata.m_lba48_quirk = 0;
        }
    }
    if (m_index == 1)
        m_encdec->create_region_88(m_patac->m_bounce, 0x10000);
    if (m_ata.m_sata)
        m_ata.m_hotplug = 0;
}

void atapi_log_error(pata_port *o, ata_port *p, int status)
{
    if ((u32)(((status >> 16) & 0xFF) - 3) > 1 || p->m_last_error == status)
        return;
    p->m_last_error = status;
    volatile ata_port *v = p;
    u64 ev[4];
    ev[1] = 0;
    ev[2] = 0;
    ev[3] = 0;
    ev[0] = ((u64)(u8)o->m_index << 56) | ((u64)(status & 0xFFFFFF) << 32)
          | ((u32)p->m_error_packet.cdb_len << 24) | ((u32)p->m_error_packet.protocol << 16)
          | ((v->m_error_interrupts & 0xFF) << 8);
    __builtin_memcpy(&ev[1], p->m_error_packet.cdb, 8);
    __builtin_memcpy(&ev[2], p->m_error_packet.cdb + 8, 8);
    post_event(225, 24, ev[0], ev[1], ev[2], 0);
}

void ata_owner_cable_message(void *, int port, ata_port *, const char *msg)
{
    u32 len = strlen(msg);
    if (len > 27)
        len = 27;
    char buf[32];
    __builtin_memcpy(buf, "STR:", 4);
    __builtin_memset(buf + 4, 0, 28);
    memcpy_stub(buf + 4, msg, len);
    buf[len + 4] = 0;
    u64 *w = (u64 *)buf;
    if (port == 0)
        post_event(225, len, w[0], w[1], w[2], w[3]);
    else
        post_event(226, len, w[0], w[1], w[2], w[3]);
}

int pata_port::start(ata_callback cb, void *arg)
{
    m_ata.m_busy = 1;
    patac_lwsync();
    if (m_ata.m_cancel) {
        m_ata.m_cancel = 0;
        m_ata.m_busy = 0;
        return -16;
    }
    if (m_patac == 0) {
        m_ata.m_busy = 0;
        return -4;
    }
    pata_tp *tp = (pata_tp *)operator new(72, std::nothrow);
    if (tp != 0) {
        tp->pad8[0] = (u64)m_encdec;
        tp->m_patac = m_patac;
        sw_timer_init(&tp->pad8[1], 0, (void (*)())&ata_port::reset_handler, &m_ata);
        m_ata.m_timer = &tp->pad8[1];
        tp->m_type[0] = 255;
        m_tp = tp;
        tp->m_port = &m_ata;
        tp->m_type[1] = 255;
        ata_command *c = (ata_command *)operator new(64, std::nothrow);
        if (c == 0) {
            m_ata_cmd = c;
            m_patac->print("new ATA_Command ERROR\n");
            goto no_tp;
        }
        c->m_target.port = 1;
        c->m_target.drive = 0;
        c->m_tp = m_tp;
        m_ata_cmd = c;
        atapi_command *a = (atapi_command *)operator new(64, std::nothrow);
        if (a == 0) {
            m_atapi = a;
            m_patac->print("new ATAPI_Command ERROR\n");
            if (m_ata_cmd != 0)
                operator delete(m_ata_cmd);
            m_ata_cmd = 0;
            goto no_tp;
        }
        a->m_drive = (atapi_drive *)m_ata_cmd;
        a->m_tp = m_tp;
        pata_tp *t = m_tp;
        m_ata.m_tp = t;
        m_atapi = a;
        m_ata.m_ata_cmd = m_ata_cmd;
        m_ata.m_atapi = a;
        m_ata.m_owner = this;
        m_ata.m_encdec = m_encdec;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_state = 0;
        patac_lwsync();
        if (m_ata.m_cancel) {
            m_ata.m_cancel = 0;
            m_ata.m_busy = 0;
            return -16;
        }
        t->start_reset(true);
        return 0;
    no_tp:
        if (m_tp != 0) {
            sw_timer_fini(&m_tp->pad8[1]);
            operator delete(m_tp);
        }
        m_tp = 0;
    } else {
        m_tp = tp;
        m_patac->print("new Pata_TP ERROR\n");
    }
    if (m_patac != 0)
        delete m_patac;
    m_ata.m_busy = 0;
    m_patac = 0;
    return -4;
}

void ata_end(pata_port *o, ata_port *port, int status)
{
    volatile ata_port *p = port;
    if (status != 0) {
        ata_log_error(p);
        p->m_patac->print("ATA PORT:");
        p->m_patac->print_num(o->m_index, 2, 16);
        p->m_patac->print(" CMD ERROR result:0x");
        p->m_patac->print_num(status, 8, 16);
        p->m_patac->print(" status reg:0x");
        p->m_patac->print_num((u32)p->m_status_reg, 4, 16);
        p->m_patac->print(" error reg:0x");
        p->m_patac->print_num((u32)p->m_error_reg, 4, 16);
        p->m_patac->print("\n");
        p->m_patac->print(" CMD backup dump \n");
        p->m_patac->print(" cm:0x");
        p->m_patac->print_num(p->m_last_tf.command, 4, 16);
        p->m_patac->print(" fe:0x");
        p->m_patac->print_num(p->m_last_tf.feature, 4, 16);
        p->m_patac->print(" sc:0x");
        p->m_patac->print_num(p->m_last_tf.count, 4, 16);
        p->m_patac->print(" ll:0x");
        p->m_patac->print_num(p->m_last_tf.lba_low, 4, 16);
        p->m_patac->print(" lm:0x");
        p->m_patac->print_num(p->m_last_tf.lba_mid, 4, 16);
        p->m_patac->print(" lh:0x");
        p->m_patac->print_num(p->m_last_tf.lba_high, 4, 16);
        p->m_patac->print(" dv:0x");
        p->m_patac->print_num(p->m_last_tf.device, 4, 16);
        p->m_patac->print(" ex:0x");
        p->m_patac->print_num(p->m_last_tf.lba48, 4, 16);
        p->m_patac->print(" pt:0x");
        p->m_patac->print_num(p->m_last_tf.protocol, 4, 16);
        p->m_patac->print("\n");
        if (p->m_cmd != 6 && p->m_cmd != 8 && p->m_cmd != 0) {
        }
    }
    p->m_kind = 0;
    p->m_phase = 0;
    p->m_state = 1;
    if (p->m_done != 0) {
        p->m_done_pending = 1;
        p->m_result = status;
    }
}

class done_guard {
public:
    spin_lock *m_lock;
    u32 m_msr;

    done_guard(spin_lock *l) : m_lock(l)
    {
        register u64 msr __asm__("r0");
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&m_lock->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(m_lock->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    ~done_guard()
    {
        spin_lock *l = m_lock;
        u32 msr = m_msr;
        __asm__ volatile("lwsync" ::: "memory");
        l->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
    }
};

static void crypt_done_ss(ata_port *port)
{
    volatile ata_port *p = port;
    bool done = false;
    {
        done_guard g(&p->m_owner->m_lock);
        p->m_crypt.kind = 0;
        if (p->m_phase == 2) {
            if (p->m_crypt.result != 0)
                ata_end(p->m_owner, port, 0x20E0000);
            else
                ata_end(p->m_owner, port, 0);
            done = true;
        }
    }
    if (done)
        ata_call_done(p);
}

static inline int ata_dma_chunk(volatile ata_port *p, bool ext)
{
    if (ext)
        return p->m_cmd == 3 ? p->m_ata_cmd->write_dma_ext((void *)p->m_buf, p->m_start, (u16)p->m_count)
                             : p->m_ata_cmd->read_dma_ext((void *)p->m_buf, p->m_start, (u16)p->m_count);
    return p->m_cmd == 3 ? p->m_ata_cmd->write_dma((void *)p->m_buf, p->m_start, (u16)p->m_chunk)
                         : p->m_ata_cmd->read_dma((void *)p->m_buf, p->m_start, (u16)p->m_chunk);
}

void ata_dma_done(pata_port *o, ata_port *port)
{
    volatile ata_port *p = port;
    int rc;
    if (p->m_status != 0) {
        if (p->m_poll > 2 || !p->m_atapi_dma)
            goto failed;
        p->m_poll++;
        rc = ata_dma_chunk(p, o->m_ata.m_ext);
        if (rc == 0)
            return;
        goto failed;
    }
    p->m_done_count += p->m_chunk;
    if ((u32)p->m_done_count >= (u32)p->m_count) {
        ata_end(p->m_owner, port, 0);
        return;
    }
    p->m_start += (u32)p->m_chunk;
    p->m_buf += (u32)(p->m_chunk * p->m_block_size);
    p->m_sb += p->m_chunk * p->m_block_size;
    {
        u32 left = p->m_count - p->m_done_count;
        p->m_chunk = left > 64 ? 64 : left;
    }
    o->m_patac->set_current_buffer(p->m_buf, p->m_sb);
    if (p->m_cmd == 3)
        rc = p->m_ata_cmd->write_dma((void *)p->m_buf, p->m_start, (u16)p->m_chunk);
    else
        rc = p->m_ata_cmd->read_dma((void *)p->m_buf, p->m_start, (u16)p->m_chunk);
    if (rc == 0)
        return;
    ata_end(p->m_owner, port, rc);
    return;
failed:
    ata_end(p->m_owner, port, p->m_status);
}

void ata_pio_done(pata_port *o, ata_port *port)
{
    volatile ata_port *p = port;
    int rc;
    if (p->m_status != 0) {
        ata_end(p->m_owner, port, p->m_status);
        return;
    }
    p->m_done_count += p->m_chunk;
    if ((u32)p->m_done_count >= (u32)p->m_count) {
        ata_end(p->m_owner, port, 0);
        return;
    }
    p->m_start += (u32)p->m_chunk;
    p->m_buf += (u32)(p->m_chunk * p->m_block_size);
    {
        u32 left = p->m_count - p->m_done_count;
        p->m_chunk = left > 64 ? 64 : left;
    }
    o->m_patac->set_current_buffer(p->m_buf, 0);
    p->m_offset = 0;
    if (p->m_cmd == 18)
        rc = p->m_ata_cmd->write_sectors((void *)p->m_buf, p->m_start, (u16)p->m_chunk);
    else
        rc = p->m_ata_cmd->read_sectors((void *)p->m_buf, p->m_start, (u16)p->m_chunk);
    if (rc != 0)
        ata_end(p->m_owner, port, rc);
}

inline bool ata_reply_none(ata_port *port)
{
    volatile ata_port *p = port;
    if (p->m_status != 0) {
        if (p->m_kind == 1)
            ata_log_error(p, true);
        else
            atapi_log_error(p->m_owner, port, p->m_status);
    }
    p->m_kind = 0;
    p->m_phase = 0;
    p->m_reply = 0;
    p->m_state = 1;
    if (p->m_done != 0) {
        p->m_done_pending = 1;
        p->m_result = p->m_status;
    }
    return false;
}

static inline void ata_end_command(volatile ata_port *p, int status)
{
    p->m_kind = 0;
    p->m_phase = 0;
    p->m_state = 1;
    if (p->m_done != 0) {
        p->m_done_pending = 1;
        p->m_result = status;
    }
}

static inline void locked_end(pata_port *, volatile ata_port *p, int status)
{
    ata_end_command(p, status);
}

static inline void locked_finish(pata_port *, volatile ata_port *p, int status)
{
    if (status != 0)
        atapi_log_error(p->m_owner, const_cast<ata_port *>(p), status);
    ata_end_command(p, status);
}
static inline void locked_fail(pata_port *, volatile ata_port *p, int status)
{
    atapi_log_error(p->m_owner, const_cast<ata_port *>(p), status);
    ata_end_command(p, status);
}

static inline int atapi_request_sense_start(volatile ata_port *p)
{
    p->m_phase = 1;
    pata_port *o = p->m_owner;
    ata_callback cb = p->m_done;
    void *arg = p->m_done_arg;
    o->m_ata.m_kind = 2;
    o->m_ata.m_start = 0;
    o->m_ata.m_count = 1;
    o->m_ata.m_buf = (u64)const_cast<u8 *>(p->m_sense);
    o->m_ata.m_sb = 0;
    o->m_ata.m_done_count = 0;
    o->m_ata.m_chunk = 0;
    o->m_ata.m_offset = 0;
    o->m_ata.m_block_size = 64;
    o->m_ata.m_cmd = 2;
    o->m_ata.m_mapped = 1;
    o->m_ata.m_reply = ata_reply_none;
    o->m_ata.m_done = cb;
    o->m_ata.m_done_arg = arg;
    return o->m_atapi->request_sense(const_cast<u8 *>(p->m_sense));
}

static inline void atapi_request_sense(volatile ata_port *p)
{
    int rc = atapi_request_sense_start(p);
    if (rc != 0)
        locked_fail(p->m_owner, p, rc);
}

void atapi_done(pata_port *, ata_port *port)
{
    volatile ata_port *p = port;
    int st = p->m_status;
    if (st != 0) {
        if (p->m_phase == 1)
            locked_fail(p->m_owner, p, 0x20B0000);
        else if (p->m_reply == 0 || p->m_reply(port))
            atapi_request_sense(port);
        return;
    }
    if (p->m_phase == 1) {
        st = 0x20B0000;
        u8 (&s)[64] = port->m_sense;
        u32 lo = ((s[2] << 16) & 0xF0000) | s[13];
        u32 hi = (s[12] << 8) | 0x2000000;
        u32 sense = lo | hi;
        if ((sense & 0xFFFFFF) != 0)
            st = sense;
        locked_fail(p->m_owner, p, st);
        return;
    }
    if (p->m_reply == 0 || p->m_reply(port))
        locked_end(p->m_owner, p, st);
}

static void crypt_done_atapi(ata_port *port)
{
    volatile ata_port *p = port;
    bool done = false;
    {
        done_guard g(&p->m_owner->m_lock);
        p->m_crypt.kind = 0;
        if (p->m_phase == 2) {
            if (p->m_crypt.result != 0)
                locked_fail(p->m_owner, p, 0x20E0000);
            else
                locked_end(p->m_owner, p, 0);
            done = true;
        }
    }
    if (done)
        ata_call_done(p);
}

void atapi_dma_done(pata_port *, ata_port *port)
{
    volatile ata_port *p = port;
    if (p->m_status != 0) {
        if (p->m_poll <= 2 && p->m_atapi_dma) {
            if (p->m_cmd == 3) {
                do {
                    p->m_poll++;
                    if (p->m_atapi->write12((void *)p->m_buf, p->m_start, p->m_count, p->m_block_size) == 0)
                        return;
                } while (p->m_poll <= 2 && p->m_atapi_dma);
            } else {
                do {
                    p->m_poll++;
                    if (p->m_atapi->read12((void *)p->m_buf, p->m_start, p->m_count, p->m_block_size) == 0)
                        return;
                } while (p->m_poll <= 2 && p->m_atapi_dma);
            }
        }
        atapi_request_sense(port);
        return;
    }
    ata_end_command(p, 0);
}

bool ata_reply_status(ata_port *p)
{
    p->m_tp->read_status((ata_status *)p->m_out[0]);
    return ata_reply_none(p);
}

void crypt_done(ata_port *p);

static inline void crypt_retry_later(volatile ata_port *p)
{
    p->m_crypt.kind = 2;
    p->start_xfer_timer(2000);
}

static inline void crypt_queue(volatile ata_port *p, void (*done)(ata_port *))
{
    ata_port *port = const_cast<ata_port *>(p);
    p->m_crypt.kind = 1;
    p->m_crypt.done = (void (*)(void *))done;
    p->m_crypt.done_arg = port;
    if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
        crypt_retry_later(p);
}

static inline u64 bounce_half(volatile ata_port *p)
{
    sb_patac *c = p->m_patac;
    return !p->m_bounce_half ? c->m_bounce : c->m_bounce + c->m_bounce_size;
}

static inline u32 bounce_half_sb(volatile ata_port *p)
{
    sb_patac *c = p->m_patac;
    return !p->m_bounce_half ? c->m_bounce_sb : c->m_bounce_sb + c->m_bounce_size;
}

static inline int crypt_write_chunk(pata_port *o, bool ext, void *buf, u64 lba, int n)
{
    if (ext)
        return o->m_ata_cmd->write_dma_ext(buf, lba, (u16)n);
    return o->m_ata_cmd->write_dma(buf, lba, (u16)n);
}

static inline int crypt_write_next(volatile ata_port *p)
{
    p->m_buf = bounce_half(p);
    p->m_sb = bounce_half_sb(p);
    p->m_patac->set_current_buffer(p->m_buf, p->m_sb);
    return crypt_write_chunk(p->m_owner, p->m_ext, (void *)p->m_buf,
                             p->m_start + (u32)p->m_done_count, p->m_chunk);
}

void crypt_write_step(ata_port *port)
{
    volatile ata_port *p = port;
    patac_lwsync();
    if (p->m_crypt.kind == 1) {
        p->m_phase = 3;
        return;
    }
    if (p->m_crypt.kind == 2) {
        p->m_crypt.kind = 1;
        if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
            crypt_retry_later(p);
        return;
    }
    int rc;
    if (p->m_status != 0) {
        if (p->m_poll > 2 || !p->m_atapi_dma) {
            ata_end(p->m_owner, port, p->m_status);
            return;
        }
        p->m_poll++;
        rc = crypt_write_chunk(p->m_owner, p->m_ext, (void *)p->m_buf,
                               p->m_start + (u32)p->m_done_count, p->m_chunk);
        if (rc == 0)
            return;
        ata_end(p->m_owner, port, 0x2030C00);
        return;
    }
    if ((u32)p->m_count <= (u32)p->m_done_count) {
        ata_end(p->m_owner, port, 0);
        return;
    }
    if (p->m_crypt.result != 0) {
        ata_end(p->m_owner, port, 0x20E0000);
        return;
    }
    if ((u32)(p->m_done_count + p->m_chunk) < (u32)p->m_count) {
        rc = crypt_write_next(p);
        if (rc != 0) {
            ata_end(p->m_owner, port, 0x2030C00);
            return;
        }
        p->m_done_count += p->m_chunk;
        {
            u32 left = p->m_count - p->m_done_count;
            p->m_chunk = left > 64 ? 64 : left;
        }
        p->m_bounce_half ^= 1;
        p->m_crypt.usr_offset = p->m_done_count * p->m_crypt.secsize;
        p->m_crypt.dsc_offset = rc;
        p->m_crypt.dsc_addr = bounce_half(p);
        p->m_crypt.lbn = p->m_start + (u32)p->m_done_count;
        p->m_crypt.num = p->m_chunk;
        crypt_queue(p, crypt_done);
        return;
    }
    rc = crypt_write_next(p);
    if (rc != 0)
        ata_end(p->m_owner, port, rc);
    p->m_done_count += p->m_chunk;
}

static inline int crypt_read_chunk(pata_port *o, bool ext, void *buf, u64 lba, u16 n)
{
    if (ext)
        return o->m_ata_cmd->read_dma_ext(buf, lba, n);
    return o->m_ata_cmd->read_dma(buf, lba, n);
}

void crypt_read_step(ata_port *port)
{
    volatile ata_port *p = port;
    patac_lwsync();
    if (p->m_crypt.kind == 1) {
        if (p->m_phase != 2)
            p->m_phase = 3;
        return;
    }
    if (p->m_crypt.kind == 2) {
        p->m_crypt.kind = 1;
        if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
            crypt_retry_later(p);
        return;
    }
    int rc;
    if (p->m_status != 0) {
        if (p->m_poll > 2 || !p->m_atapi_dma) {
            ata_end(p->m_owner, port, p->m_status);
            return;
        }
        p->m_poll++;
        rc = crypt_read_chunk(p->m_owner, p->m_ext, (void *)p->m_buf, p->m_start, p->m_chunk);
        if (rc == 0)
            return;
        ata_end(p->m_owner, port, 0x2031100);
        return;
    }
    if (p->m_crypt.result != 0) {
        ata_end(p->m_owner, port, 0x20E0000);
        return;
    }
    p->m_crypt.dsc_offset = p->m_done_count * p->m_crypt.secsize;
    p->m_crypt.usr_offset = p->m_done_count * p->m_crypt.secsize;
    p->m_crypt.lbn = p->m_start;
    p->m_crypt.num = p->m_chunk;
    p->m_done_count += p->m_chunk;
    if ((u32)p->m_done_count < (u32)p->m_count) {
        p->m_start += (u32)p->m_chunk;
        p->m_buf += (u32)(p->m_chunk * p->m_block_size);
        p->m_sb += p->m_chunk * p->m_block_size;
        u32 left = p->m_count - p->m_done_count;
        p->m_chunk = left > 64 ? 64 : left;
        p->m_patac->set_current_buffer(p->m_buf, p->m_sb);
        rc = crypt_read_chunk(p->m_owner, p->m_ext, (void *)p->m_buf, p->m_start, p->m_chunk);
        if (rc != 0) {
            ata_end(p->m_owner, port, 0x2031100);
            return;
        }
        crypt_queue(p, crypt_done);
        return;
    }
    p->m_crypt.kind = 1;
    p->m_phase = 2;
    p->m_crypt.done = (void (*)(void *))crypt_done;
    p->m_crypt.done_arg = port;
    if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
        crypt_retry_later(p);
}

static inline void locked_step(pata_port *, void (*step)(ata_port *), ata_port *p)
{
    step(p);
}

void crypt_done(ata_port *port)
{
    volatile ata_port *p = port;
    bool done = false;
    {
        done_guard g(&p->m_owner->m_lock);
        patac_lwsync();
        p->m_crypt.kind = 0;
        if (p->m_phase == 2) {
            if (p->m_crypt.result != 0)
                ata_end(p->m_owner, port, 0x20E0000);
            else
                ata_end(p->m_owner, port, 0);
            done = true;
        } else if (p->m_phase == 3) {
            p->m_phase = 0;
            int cmd = p->m_cmd;
            if (cmd == 7)
                locked_step(p->m_owner, crypt_read_step, port);
            else if (cmd == 8)
                locked_step(p->m_owner, crypt_write_step, port);
        }
    }
    if (done)
        ata_call_done(p);
}

void atapi_crypt_read_step(ata_port *port)
{
    volatile ata_port *p = port;
    if (p->m_crypt.kind == 1) {
        p->start_xfer_timer(2000);
        return;
    }
    if (p->m_crypt.kind == 2) {
        p->m_crypt.kind = 1;
        if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
            crypt_retry_later(p);
        return;
    }
    if (p->m_status != 0) {
        if (p->m_poll <= 2 && p->m_atapi_dma) {
            do {
                p->m_poll++;
                if (p->m_atapi->read12((void *)p->m_buf, p->m_start, p->m_chunk,
                                       p->m_block_size) == 0)
                    return;
            } while (p->m_poll <= 2 && p->m_atapi_dma);
        }
        atapi_request_sense(p);
        return;
    }
    if (p->m_crypt.result != 0) {
        atapi_log_error(p->m_owner, port, 0x20E0000);
        ata_end_command(port, 0x20E0000);
        return;
    }
    p->m_crypt.dsc_offset = p->m_done_count * p->m_crypt.secsize;
    p->m_crypt.usr_offset = p->m_done_count * p->m_crypt.secsize;
    p->m_crypt.lbn = p->m_start;
    p->m_crypt.num = p->m_chunk;
    p->m_done_count += p->m_chunk;
    if ((u32)p->m_done_count < (u32)p->m_count) {
        p->m_start += p->m_chunk;
        p->m_buf += (u32)(p->m_chunk * p->m_block_size);
        p->m_sb += p->m_chunk * p->m_block_size;
        u32 left = p->m_count - p->m_done_count;
        p->m_chunk = left > 64 ? 64 : left;
        p->m_patac->set_current_buffer(p->m_buf, p->m_sb);
        while (p->m_atapi->read12((void *)p->m_buf, p->m_start, p->m_chunk,
                                  p->m_block_size) != 0) {
            if (p->m_atapi_dma)
                p->m_poll++;
            if (p->m_poll > 2 || !p->m_atapi_dma) {
                atapi_request_sense(p);
                return;
            }
        }
        crypt_queue(p, crypt_done_atapi);
        return;
    }
    p->m_crypt.kind = 1;
    p->m_phase = 2;
    p->m_crypt.done = (void (*)(void *))crypt_done_atapi;
    p->m_crypt.done_arg = port;
    if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
        crypt_retry_later(p);
}

void atapi_complete(pata_port *o, ata_port *port)
{
    volatile ata_port *p = port;
    if (p->m_status != 0) {
        __builtin_memcpy((void *)&p->m_error_packet, (const void *)&p->m_last_packet, sizeof port->m_last_packet);
        p->m_error_interrupts = p->m_interrupts;
    }
    switch (p->m_cmd) {
    case 1:
    case 3:
        atapi_dma_done(o, port);
        break;
    case 2:
    case 4:
    case 11:
        atapi_done(o, port);
        break;
    case 7:
        atapi_crypt_read_step(port);
        break;
    case 12:
    case 13:
    case 14:
    case 15: {
        int st = o->m_ata.m_status != 0 ? 0x20B0000 : 0;
        if (p->m_reply != 0 && !p->m_reply(port))
            break;
        if (p->m_status != 0) {
            int rc = atapi_request_sense_start(p);
            if (rc == 0)
                break;
            st = rc;
        }
        locked_finish(p->m_owner, p, st);
        break;
    }
    }
}

void ss_read_step(ata_port *port)
{
    volatile ata_port *p = port;
    if (p->m_crypt.kind == 1) {
        p->start_xfer_timer(2000);
        return;
    }
    if (p->m_crypt.kind == 2) {
        p->m_crypt.kind = 1;
        if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
            crypt_retry_later(p);
        return;
    }
    if (p->m_status != 0) {
        if (p->m_poll > 2 || !p->m_atapi_dma) {
            ata_end(p->m_owner, port, p->m_status);
            return;
        }
        p->m_poll++;
        if (p->m_ata_cmd->read_dma_ext((void *)p->m_buf, p->m_start, (u16)p->m_chunk) == 0)
            return;
        ata_end(p->m_owner, port, 0x2031100);
        return;
    }
    if (p->m_crypt.result != 0) {
        ata_end(p->m_owner, port, 0x20E0000);
        return;
    }
    p->m_crypt.dsc_offset = ((u32)p->m_done_count >> 2) * p->m_crypt.secsize;
    p->m_crypt.usr_offset = ((u32)p->m_done_count >> 2) * p->m_crypt.secsize;
    p->m_crypt.lbn = p->m_crypt_block;
    p->m_crypt.num = (u32)p->m_chunk >> 2;
    p->m_crypt_block += (u32)p->m_chunk >> 2;
    p->m_done_count += p->m_chunk;
    if ((u32)p->m_done_count < (u32)p->m_count) {
        p->m_start += (u32)p->m_chunk;
        p->m_buf += (u32)(p->m_chunk * p->m_block_size);
        p->m_sb += p->m_chunk * p->m_block_size;
        u32 left = p->m_count - p->m_done_count;
        p->m_chunk = left > 64 ? 64 : left;
        p->m_patac->set_current_buffer(p->m_buf, p->m_sb);
        if (p->m_ata_cmd->read_dma_ext((void *)p->m_buf, p->m_start, (u16)p->m_chunk) != 0) {
            ata_end(p->m_owner, port, 0x2031100);
            return;
        }
        crypt_queue(p, crypt_done_ss);
        return;
    }
    p->m_crypt.kind = 1;
    p->m_phase = 2;
    p->m_crypt.done = (void (*)(void *))crypt_done_ss;
    p->m_crypt.done_arg = port;
    if (p->m_encdec->queue_storage(&port->m_crypt) != 0)
        crypt_retry_later(p);
}

void ata_complete_cmd(pata_port *o, ata_port *p)
{
    volatile ata_port *vp = p;
    switch (p->m_cmd) {
    case 1:
    case 3:
        ata_dma_done(o, p);
        break;
    case 17:
    case 18:
        ata_pio_done(o, p);
        break;
    case 16:
        ss_read_step(p);
        break;
    case 12:
    case 13:
    case 14:
    case 15: {
        int st = o->m_ata.m_status != 0 ? 0x20B0000 : 0;
        if (vp->m_reply != 0 && !vp->m_reply(p))
            break;
        ata_end(p->m_owner, p, st);
        break;
    }
    case 2:
    case 4:
    case 11:
        if (p->m_status == 0) {
            if (vp->m_reply != 0 && !vp->m_reply(p))
                break;
            ata_end(p->m_owner, p, 0);
        } else {
            if (vp->m_reply != 0 && !vp->m_reply(p))
                break;
            ata_end(p->m_owner, p, p->m_status);
        }
        break;
    case 8:
        crypt_write_step(p);
        break;
    case 7:
        crypt_read_step(p);
        break;
    }
}

int ata_owner_complete(void *owner, ata_port *p)
{
    if (p->m_kind == 1)
        ata_complete_cmd((pata_port *)owner, p);
    if (p->m_kind == 2)
        atapi_complete((pata_port *)owner, p);
    return 0;
}

void xfer_timeout(void *arg)
{
    ata_port *port = (ata_port *)arg;
    volatile ata_port *p = port;
    {
        done_guard g(&p->m_owner->m_lock);
        if (p->m_kind == 1) {
            switch (p->m_cmd) {
            case 8:
                locked_step(p->m_owner, crypt_write_step, port);
                break;
            case 16:
                locked_step(p->m_owner, ss_read_step, port);
                break;
            case 7:
                locked_step(p->m_owner, crypt_read_step, port);
                break;
            }
        } else if (p->m_kind == 2 && p->m_cmd == 7) {
            locked_step(p->m_owner, atapi_crypt_read_step, port);
        }
    }
    ata_call_done(p);
}

u32 pata_port::read_write_ss(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr,
                             u64 lpar, u32 flags, ata_callback cb, void *arg, bool ext)
{
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata.m_kind = 1;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_reply = 0;
        m_ata.m_lpar = lpar;
        if (m_encdec->test_mode() != 0 || m_index != 1)
            goto failed;
        m_ata_cmd->set_drive(drive);
        u64 sb;
        if (m_patac->dma_buffer(addr, m_ata.m_lpar, count * sector_size, &sb) != 0)
            goto failed;
        m_ata.m_start = start;
        m_ata.m_count = count;
        m_ata.m_flags = flags;
        m_ata.m_done_count = 0;
        m_ata.m_block_size = sector_size;
        m_ata.m_chunk = count > 64 ? 64 : count;
        m_ata.m_buf = addr;
        m_ata.m_poll = 0;
        m_ata.m_phase = 0;
        m_ata.m_bounce_half = 0;
        m_ata.m_ext = ext;
        m_ata.m_crypt.ss_io_count = 0;
        m_ata.m_crypt.xts = (flags & 0x40000000) != 0;
        m_ata.m_crypt.lbn = start;
        m_ata.m_crypt.num = m_ata.m_chunk;
        m_ata.m_crypt.secsize = sector_size;
        m_ata.m_crypt.key = 1;
        m_ata.m_crypt.key_slot = 2;
        m_ata.m_crypt.result = 0;
        m_ata.m_crypt.kind = 0;
        m_ata.m_crypt.usr_addr = m_ata.m_buf;
        m_ata.m_crypt.usr_offset = 0;
        m_ata.m_crypt.usr_lpar = m_ata.m_lpar;
        m_ata.m_crypt.dsc_offset = 0;
        m_ata.m_crypt.dsc_lpar = m_ata.m_lpar;
        m_ata.m_sb = sb;
        if (flags & 8) {
            m_ata.m_cmd = 8;
            m_ata.m_phase = 3;
            m_ata.m_crypt.enc_or_dec = 1;
            m_ata.m_crypt.dsc_addr = bounce_half(&m_ata);
            m_ata.m_crypt.dsc_lpar = 0;
            m_ata.m_crypt.kind = 1;
            m_ata.m_crypt.done = (void (*)(void *))crypt_done;
            m_ata.m_crypt.done_arg = &m_ata;
            rc = m_encdec->queue_storage(&m_ata.m_crypt);
            if (rc != 0) {
                m_ata.m_crypt.kind = 2;
                m_ata.start_xfer_timer(2000);
                rc = 0;
            }
            return rc;
        }
        m_ata.m_cmd = 7;
        m_patac->set_current_buffer(m_ata.m_buf, sb);
        m_ata.m_crypt.enc_or_dec = flags & 8;
        m_ata.m_crypt.dsc_addr = m_ata.m_buf;
        rc = m_ata.m_ext ? m_ata_cmd->read_dma_ext((void *)addr, start, (u16)m_ata.m_chunk)
                         : m_ata_cmd->read_dma((void *)addr, start, (u16)m_ata.m_chunk);
        if (rc == 0)
            return rc;
    failed:
        rc = 0x2050000;
        m_ata.m_kind = 0;
        m_ata.m_phase = 0;
        m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::read_write_ext(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr,
                              u64 lpar, u32 flags, ata_callback cb, void *arg)
{
    if (flags & 0x40000004) {
        if (start >= m_ata.m_part_start[drive] && start + count <= m_ata.m_part_end[drive] + 1)
            return read_write_crypt(drive, start, count, sector_size, addr, lpar, flags, cb, arg);
        if (m_index == 1)
            return read_write_ss(drive, start, count, sector_size, addr, lpar, flags, cb, arg,
                                 true);
    }
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata.m_kind = 1;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_reply = 0;
        m_ata.m_lpar = lpar;
        u64 sb;
        if (m_encdec->test_mode() != 0
            || (m_ata_cmd->set_drive(drive),
                m_patac->dma_buffer(addr, lpar, count * sector_size, &sb) != 0)) {
            rc = 0x2050000;
        } else {
            m_ata.m_start = start;
            m_ata.m_count = count;
            m_ata.m_flags = flags;
            m_ata.m_ext = 1;
            m_ata.m_buf = addr;
            m_ata.m_done_count = 0;
            m_ata.m_chunk = count;
            m_ata.m_block_size = sector_size;
            m_ata.m_poll = 0;
            m_ata.m_reply = 0;
            m_patac->set_current_buffer(addr, sb);
            m_ata.m_sb = sb;
            if (flags & 8) {
                m_ata.m_cmd = 3;
                rc = m_ata_cmd->write_dma_ext((void *)addr, start, (u16)count);
            } else {
                m_ata.m_cmd = 1;
                rc = m_ata_cmd->read_dma_ext((void *)addr, start, (u16)count);
            }
            if (rc == 0)
                return rc;
        }
        m_ata.m_kind = 0;
        m_ata.m_phase = 0;
        m_ata.m_state = 1;
    }
    return rc;
}

u32 pata_port::read_write(u8 drive, u64 start, u32 count, u32 sector_size, u64 addr,
                          u64 lpar, u32 flags, ata_callback cb, void *arg)
{
    if ((flags & 0x40000004) && m_index == 1)
        return read_write_ss(drive, start, count, sector_size, addr, lpar, flags, cb, arg, false);
    spin_lock::guard g(&m_lock);
    patac_lwsync();
    u32 rc = 0x2000000;
    if (m_ata.m_state != 0) {
        m_ata.m_state = 0;
        m_ata.m_kind = 1;
        m_ata.m_done = cb;
        m_ata.m_done_arg = arg;
        m_ata.m_reply = 0;
        m_ata.m_lpar = lpar;
        u64 sb;
        if (m_encdec->test_mode() != 0
            || (m_ata_cmd->set_drive(drive),
                m_patac->dma_buffer(addr, lpar, count * sector_size, &sb) != 0)) {
            rc = 0x2050000;
        } else {
            m_ata.m_start = start;
            m_ata.m_count = count;
            m_ata.m_flags = flags;
            m_ata.m_ext = 0;
            m_ata.m_buf = addr;
            m_ata.m_done_count = 0;
            m_ata.m_block_size = sector_size;
            m_ata.m_poll = 0;
            m_ata.m_chunk = count > 64 ? 64 : count;
            m_ata.m_reply = 0;
            m_patac->set_current_buffer(addr, sb);
            m_ata.m_sb = sb;
            if (flags & 8) {
                m_ata.m_cmd = 3;
                rc = m_ata_cmd->write_dma((void *)addr, start, (u16)m_ata.m_chunk);
            } else {
                m_ata.m_cmd = 1;
                rc = m_ata_cmd->read_dma((void *)addr, start, (u16)m_ata.m_chunk);
            }
            if (rc == 0)
                return rc;
        }
        m_ata.m_kind = 0;
        m_ata.m_phase = 0;
        m_ata.m_state = 1;
    }
    return rc;
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
static second_unit s_second_unit;
