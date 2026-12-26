#define ENCDEC_DRIVER_UNIT
#include "iosys_encdec.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

static const u32 ss_mode_op[5] = { 0, 4, 5, 6, 6 };
static const u32 ss_mode_enc[5] = { 1, 1, 1, 0, 1 };
static const u32 ss_mode_key[5] = { 0, 1, 1, 1, 1 };

typedef volatile encdec_context shared_context;

static inline ioif_device *bus_of(encdec_driver *d)
{
    return d->m_ctx->device->m_bus;
}

int encdec_driver::kgen_xts(u32 *req, u32 len, u64 addr, u32 size, u64 lpar)
{
    if (len <= 7)
        return -1;
    u32 n = req[1];
    if (n == 0)
        return -1;
    if (n > 32)
        return -1;
    if ((n << 11) > size)
        return -1;
    u32 sb = (bus_of(this))->bus_of(lpar, addr);
    if (sb == 0)
        return -1;
    int rc = m_device->edec_xts(sb, 1, req[1], 2048, 0, req[0]);
    if (rc == 0) {
        m_device->clear_interrupts();
        m_device->start();
    }
    return rc;
}

int encdec_driver::kgen_ss(u32 *req, u32 len, u64 addr, u32 size, u64 lpar)
{
    if (len <= 7)
        return -1;
    if (req[0] > 4)
        return -1;
    u32 n = req[1];
    if (n == 0 || (n & 0x3FFF) != 0)
        return -1;
    if (n > 0x800000)
        return -1;
    if (req[0] == 0)
        n += 20;
    if (n > size)
        return -1;
    u32 sb = (bus_of(this))->bus_of(lpar, addr);
    if (sb == 0)
        return -1;
    int rc;
    rc = m_device->edec_ss(sb, ss_mode_key[req[0]], ss_mode_enc[req[0]], 1,
                           req[1], ss_mode_op[req[0]], 0);
    if (rc == 0) {
        m_device->clear_interrupts();
        m_device->start();
    }
    return rc;
}

int encdec_driver::edec_dbuf(encdec_request *r)
{
    ioif_device *bus = bus_of(this);
    u32 usr = bus->bus_of(r->usr_lpar, r->usr_addr);
    u32 dsc = bus->bus_of(r->dsc_lpar, r->dsc_addr);
    if (usr == 0 || dsc == 0) {
        m_device->print("ENCDEC TransLparAddrToSbAddr invalid address\n");
        if (usr == 0) {
            m_device->print(" request usrbuf lpar_addr:0x");
            m_device->print_number(r->usr_addr, 16, 16);
            m_device->print(" lpar_id :0x");
            m_device->print_number(r->usr_lpar, 16, 16);
        }
        if (dsc == 0) {
            m_device->print(" request dscbuf lpar_addr:0x");
            m_device->print_number(r->dsc_addr, 16, 16);
            m_device->print(" lpar_id :0x");
            m_device->print_number(r->dsc_lpar, 16, 16);
        }
        m_device->print(" req size:0x");
        m_device->print_number(r->num * r->secsize, 8, 16);
        m_device->print("\n");
        return -1;
    }
    m_device->set_stg_ss_dbuf2(r->enc_or_dec, usr + r->usr_offset, dsc + r->dsc_offset,
                               r->lbn, r->num, r->secsize, r->key);
    m_device->clear_interrupts();
    m_device->start();
    return 0;
}

int encdec_driver::edec_param(u32 *param, u64, u64 dsc, u64, u64 lpar)
{
    encdec_request r;
    r.dsc_addr = dsc;
    r.dsc_offset = 0;
    r.usr_offset = 0;
    r.dsc_lpar = lpar;
    r.usr_addr = (u64)param;
    r.usr_lpar = lpar;
    r.lbn = param[0];
    r.num = param[1];
    r.secsize = param[2];
    r.key = param[3];
    return edec_dbuf(&r);
}

int encdec_driver::xts_xor(u64 in, u64 in_lpar, u64 out, u64 out_lpar, u32 num, u32 secsize)
{
    u32 total = num * secsize;
    u64 in_phys, out_phys;
    u64 in_left = 0, out_left = 0;
    u32 done = 0;
    switch (total) {
    case 0:
        return 0;
    }
    do {
        if (in_left == 0) {
            u64 size = 0, off = 0;
            if (m_ctx->device->sb_to_phys(in, in_lpar, &in_phys, &size, &off) != 0) {
                console_puts("EdecXTS_XorWithMask");
                console_puts(": in_ba addr invalid?: ");
                g_console.set_base(16);
                put_long(in);
                console_puts("\n");
            }
            in_left = total > size - off ? size - off : total;
        }
        if (out_left == 0) {
            u64 size = 0, off = 0;
            if (m_ctx->device->sb_to_phys(out, out_lpar, &out_phys, &size, &off) != 0) {
                console_puts("EdecXTS_XorWithMask");
                console_puts(": out_ba addr invalid?: ");
                g_console.set_base(16);
                put_long(out);
                console_puts("\n");
            }
            out_left = total > size - off ? size - off : total;
        }
        u64 n = in_left;
        if (n > out_left)
            n = out_left;
        m_device->xts_xor(done, in_phys, out_phys, n, secsize);
        in_left -= n;
        in += n;
        out_left -= n;
        in_phys += n;
        out_phys += n;
        out += n;
        done += n;
    } while (total > done);
    return 0;
}

int encdec_driver::edec_xts3_out(encdec_request *r)
{
    int rc;
    m_ctx->mode = 3;
    ioif_device *bus = m_ctx->device->m_bus;
    u32 dsc = bus->bus_of(r->dsc_lpar, r->dsc_addr);
    if (__builtin_expect(dsc == 0, 0)) {
        m_device->print("ENCDEC EdecXTS3 TransLparAddrToSbAddr invalid address\n");
        m_device->print(" request dscbuf lpar_addr:0x");
        m_device->print_number(r->dsc_addr, 16, 16);
        m_device->print(" lpar_id :0x");
        m_device->print_number(r->dsc_lpar, 16, 16);
        m_device->print(" req size:0x");
        m_device->print_number(r->num * r->secsize, 8, 16);
        m_device->print("\n");
        rc = -1;
    } else if (r->enc_or_dec == 0) {
        u32 usr = bus->bus_of(r->usr_lpar, r->usr_addr);
        if (usr != 0) {
            xts_xor(dsc + r->dsc_offset, r->dsc_lpar, usr + r->usr_offset, r->usr_lpar,
                    r->num, r->secsize);
            rc = 0;
        } else {
            m_device->print("ENCDEC EdecXTS3 TransLparAddrToSbAddr invalid address\n");
            m_device->print(" request usrbuf lpar_addr:0x");
            m_device->print_number(r->usr_addr, 16, 16);
            m_device->print(" lpar_id :0x");
            m_device->print_number(r->usr_lpar, 16, 16);
            m_device->print(" req size:0x");
            m_device->print_number(r->num * r->secsize, 8, 16);
            m_device->print("\n");
            rc = -1;
        }
    } else {
        xts_xor(dsc + r->dsc_offset, r->dsc_lpar, dsc + r->dsc_offset, r->dsc_lpar, r->num,
                r->secsize);
        rc = 0;
    }
    return rc;
}

int encdec_driver::edec_xts3_in(encdec_request *r)
{
    int rc;
    m_ctx->mode = 2;
    u32 dsc = m_ctx->device->m_bus->bus_of(r->dsc_lpar, r->dsc_addr);
    if (__builtin_expect(dsc == 0, 0)) {
        m_device->print("ENCDEC TransLparAddrToSbAddr invalid address\n");
        m_device->print(" request dscbuf lpar_addr:0x");
        m_device->print_number(r->dsc_addr, 16, 16);
        m_device->print(" lpar_id :0x");
        m_device->print_number(r->dsc_lpar, 16, 16);
        m_device->print(" req size:0x");
        m_device->print_number(r->num * r->secsize, 8, 16);
        m_device->print("\n");
        rc = -1;
    } else {
        if (r->enc_or_dec == 0) {
            xts_xor(dsc + r->dsc_offset, r->dsc_lpar, dsc + r->dsc_offset, r->dsc_lpar,
                    r->num, r->secsize);
        } else {
            u32 usr = m_ctx->device->m_bus->bus_of(r->usr_lpar, r->usr_addr);
            if (usr == 0) {
                m_device->print("ENCDEC TransLparAddrToSbAddr invalid address\n");
                m_device->print(" request usrbuf lpar_addr:0x");
                m_device->print_number(r->usr_addr, 16, 16);
                m_device->print(" lpar_id :0x");
                m_device->print_number(r->usr_lpar, 16, 16);
                m_device->print(" req size:0x");
                m_device->print_number(r->num * r->secsize, 8, 16);
                m_device->print("\n");
                rc = -1;
                goto done;
            }
            xts_xor(usr + r->usr_offset, r->usr_lpar, dsc + r->dsc_offset, r->dsc_lpar,
                    r->num, r->secsize);
        }
        u32 n = 0;
        u32 sb = dsc + r->dsc_offset;
        m_device->add_xts(&n, r->enc_or_dec, sb, sb, r->num * r->secsize, r->key);
        m_device->terminate(n);
        m_device->clear_interrupts();
        m_device->start();
        rc = 0;
    }
done:
    return rc;
}

__attribute__((used)) inline int encdec_driver::edec_iv(encdec_request *r)
{
    m_ctx->mode = 1;
    u32 n = 0;
    m_device->add_iv(&n, (u32)r->lbn, r->num, r->secsize, r->key_slot);
    m_device->terminate(n);
    m_device->clear_interrupts();
    m_device->start();
    return 0;
}

int encdec_driver::edec_storage(encdec_request *r)
{
    u32 usr = (bus_of(this))->bus_of(r->usr_lpar, r->usr_addr);
    u32 ss = (u32)r->ss_sb_addr;
    if (usr == 0 || ss == 0) {
        m_device->print("ENCDEC TransLparAddrToSbAddr invalid address\n");
        if (usr == 0) {
            m_device->print(" request usrbuf lpar_addr:0x");
            m_device->print_number(r->usr_addr, 16, 16);
            m_device->print(" lpar_id :0x");
            m_device->print_number(r->usr_lpar, 16, 16);
        }
        if (ss == 0) {
            m_device->print(" sb_src:0x");
            m_device->print_number(ss, 16, 16);
        }
        m_device->print(" req size:0x");
        m_device->print_number(r->num * r->secsize, 8, 16);
        m_device->print("\n");
        return -1;
    }
    m_device->set_stg_ss_dbuf(r->enc_or_dec, usr + r->usr_offset, ss + r->dsc_offset, r->lbn,
                              r->num, r->secsize, r->key);
    m_device->clear_interrupts();
    m_device->start();
    return 0;
}

int encdec_driver::edec_ss(encdec_request *r)
{
    if (g_encdec_debug > 0)
        console_puts("EdecSS start.\n");
    if (r->ss_kind == 2)
        return edec_storage(r);
    u32 usr = (bus_of(this))->bus_of(r->usr_lpar, r->usr_addr);
    if (usr == 0)
        return -1;
    u32 u = usr + r->usr_offset;
    if (r->enc_or_dec == 0)
        m_device->set_stg_ss_dbuf2(0, u, u, r->lbn, r->num, r->secsize, r->key);
    else
        m_device->set_stg_ss(r->enc_or_dec, u, r->ss_sb_addr, r->ss_io_count, r->lbn, r->num,
                             r->secsize, r->key);
    m_device->clear_interrupts();
    m_device->start();
    if (g_encdec_debug > 0)
        console_puts("EdecSS end. DMA Kicked\n");
    return 0;
}

int encdec_driver::kgen1(u16 *in, u32 in_len, u16 *out, u32 out_len)
{
    if (g_encdec_debug > 0)
        console_puts("EdecKgen1 start.\n");
    if (in_len <= 63)
        return -1;
    memset_stub(out, 0, out_len);
    if (in[0] != 1) {
        out[0] = 8;
        return 0;
    }
    m_device->clear_kgen();
    m_device->set_kgen_iv((u32 *)(in + 2));
    m_device->set_kgen_key((u32 *)(in + 10));
    if (m_device->kgen_error() != 0) {
        out[0] = 7;
        return 0;
    }
    if (m_device->kgen_wait_ready() != 0)
        return -1;
    out[0] = 2;
    m_device->read_kgen_out0((u32 *)(out + 2));
    if (m_device->kgen_start() != 0)
        return -1;
    m_device->read_kgen_out1((u32 *)(out + 18));
    if (g_encdec_debug > 0)
        console_puts("EdecKgen1 end.\n");
    return 0;
}

int encdec_driver::kset(u64 in, u16 *param, u32 len, u64 arg, u8 *result, u32, u64 lpar)
{
    if (g_encdec_debug > 0)
        console_puts("EdecKset start.\n");
    int rc = -1;
    if (len > 0x5F) {
        rc = 0;
        if (param[0] == 1) {
            u64 sb = (bus_of(this))->bus_of(lpar, in);
            rc = -1;
            if (sb != 0) {
                encdec_context *ctx = m_ctx;
                ctx->command = 131;
                ctx->kset_result = result;
                ctx->kset_arg = arg;
                m_device->kgen_flash(sb + 4, 16, sb + 20, 64);
                m_device->clear_interrupts();
                m_device->start();
                rc = 0;
                if (g_encdec_debug > 0) {
                    console_puts("EdecKset end.\n");
                    return 0;
                }
            }
        } else {
            result[1] = 0;
            *(u16 *)result = 4;
            result[2] = 0;
            result[3] = 0;
            result[4] = 0;
            result[5] = 0;
            result[6] = 0;
            result[7] = 0;
            result[8] = 0;
            result[9] = 0;
            result[10] = 0;
            result[11] = 0;
            result[12] = 0;
            result[13] = 0;
            result[14] = 0;
            result[15] = 0;
        }
    }
    return rc;
}

int encdec_driver::kgen2(u16 *in, u32 in_len, u16 *out, u32 out_len)
{
    if (g_encdec_debug > 0)
        console_puts("EdecKgen2 start.\n");
    if (in_len <= 0x2F)
        return -1;
    memset_stub(out, 0, out_len);
    if (in[0] != 3) {
        out[0] = 8;
        return 0;
    }
    m_device->set_kgen_seed((u32 *)(in + 2));
    switch (m_device->kgen_wait_done()) {
    case 0x20000:
        out[0] = 5;
        break;
    case 0x40000:
        out[0] = 4;
        break;
    default:
        return -1;
    }
    if (g_encdec_debug > 0)
        console_puts("EdecKgen2 end.\n");
    return 0;
}

void encdec_driver::kgen_flash()
{
    if (g_encdec_debug > 0)
        console_puts("EdecKgenFlash.\n");
    m_device->clear_kgen();
}

static inline encdec_request *running(shared_context *ctx)
{
    return const_cast<encdec_request *>(ctx->current);
}

static inline u32 next_index(shared_context *ctx)
{
    u32 i = ctx->queue_index + 1;
    if (i > 31)
        i = 0;
    return i;
}

void encdec_driver::run_queue(encdec_driver *drv, encdec_context *context)
{
    shared_context *ctx = context;
    u32 i = next_index(ctx);
    int rc = -1;
    if (ctx->queue[i].state == 1)
        return;
    int tries = 0;
    do {
        ctx->queue_index = i;
        ctx->queue[ctx->queue_index].state = 2;
        ctx->busy = 1;
        switch (ctx->queue[i].cmd) {
        case 129:
            ctx->kgen_busy = 1;
            rc = ctx->driver->kgen1((u16 *)ctx->queue[i].in, ctx->queue[i].in_len, (u16 *)ctx->queue[i].out, ctx->queue[i].out_len);
            sub_274814(ctx->client, ctx->queue[i].tag, rc);
            if (rc != 0) {
                rc = -1;
                ctx->kgen_busy = 0;
                ctx->queue[i].state = 1;
            }
            break;
        case 134:
            ctx->command = 134;
            ctx->tag = ctx->queue[i].tag;
            ctx->current = ctx->queue[i].req;
            ctx->saved_lbn = ctx->current->lbn;
            ctx->total = ctx->current->num;
            ctx->saved_usr_offset = ctx->current->usr_offset;
            ctx->saved_dsc_offset = ctx->current->dsc_offset;
            ctx->done = 0;
            ctx->current->num = ctx->current->num > 1008 ? 1008 : ctx->current->num;
            if (ctx->current->ss_kind != 0) {
                rc = ctx->driver->edec_ss(running(ctx));
            } else if (ctx->current->xts != 0) {
                ctx->current->num = ctx->current->num > 256 ? 256 : ctx->current->num;
                rc = ctx->driver->edec_iv(running(ctx));
                break;
            } else {
                rc = ctx->driver->edec_dbuf(running(ctx));
            }
            if (rc != 0) {
                ctx->current->result = rc;
                ctx->current->done(ctx->current->done_arg);
                ctx->queue[i].state = 1;
            }
            break;
        case 135: {
            u32 status = 0x2050000;
            if (ctx->queue[i].in_len == 4) {
                drv->m_device->set_key_index(*(u32 *)ctx->queue[i].in);
                status = 0;
            }
            rc = -1;
            sub_274814(ctx->client, ctx->queue[i].tag, status);
            ctx->queue[i].state = 1;
            break;
        }
        case 136:
            ctx->command = 136;
            ctx->tag = ctx->queue[i].tag;
            rc = ctx->driver->kgen_ss((u32 *)ctx->queue[i].in, ctx->queue[i].in_len, ctx->queue[i].a30, ctx->queue[i].out_len, ctx->queue[i].a48);
            if (rc != 0) {
                ctx->queue[i].state = 1;
                sub_274814(ctx->client, ctx->queue[i].tag, rc);
            }
            break;
        case 137:
            ctx->command = 137;
            ctx->tag = ctx->queue[i].tag;
            rc = ctx->driver->kgen_xts((u32 *)ctx->queue[i].in, ctx->queue[i].in_len, ctx->queue[i].a30, ctx->queue[i].out_len, ctx->queue[i].a48);
            if (rc != 0) {
                ctx->queue[i].state = 1;
                sub_274814(ctx->client, ctx->queue[i].tag, rc);
            }
            break;
        case 130:
        case 131:
        case 132:
        case 133:
            break;
        }
        i = next_index(ctx);
        if (rc == 0)
            break;
        if (tries++ == 30)
            break;
    } while (ctx->queue[i].state != 1);
}

void encdec_driver::complete(encdec_driver *drv, encdec_context *context)
{
    shared_context *ctx = context;
    switch ((int)ctx->command) {
    case 134: {
        if (g_encdec_debug > 0)
            console_puts("Encdec decsec.\n");
        if (ctx->status != 0)
            goto finish;
        if (ctx->current->xts != 0 && ctx->mode != 3) {
            if (ctx->mode == 1) {
                ctx->current->result = ctx->driver->edec_xts3_in(running(ctx));
                return;
            }
            if (ctx->mode == 2)
                ctx->current->result = ctx->driver->edec_xts3_out(running(ctx));
        }
        ctx->done += ctx->current->num;
        if (ctx->done >= ctx->total)
            goto finish;
        ctx->current->lbn += ctx->current->num;
        ctx->current->usr_offset += ctx->current->num * ctx->current->secsize;
        ctx->current->dsc_offset += ctx->current->num * ctx->current->secsize;
        {
            u32 left = ctx->total - ctx->done;
            ctx->current->num = left > 1008 ? 1008 : left;
            if (ctx->current->ss_kind != 0) {
                ctx->current->result = ctx->driver->edec_ss(running(ctx));
            } else if (ctx->current->xts != 0) {
                ctx->current->num = left > 256 ? 256 : left;
                ctx->current->result = ctx->driver->edec_iv(running(ctx));
            } else {
                ctx->current->result = ctx->driver->edec_dbuf(running(ctx));
            }
        }
        if (ctx->current->result == 0)
            return;
    finish:
        ctx->current->lbn = ctx->saved_lbn;
        ctx->current->num = ctx->total;
        ctx->current->usr_offset = ctx->saved_usr_offset;
        ctx->current->dsc_offset = ctx->saved_dsc_offset;
        ctx->current->result = ctx->status;
        ctx->command = 0;
        ctx->current->done(ctx->current->done_arg);
        break;
    }
    case 131:
        if (ctx->status == 0) {
            if (g_encdec_debug > 0)
                console_puts("EdecKset OK.\n");
            u16 *status = (u16 *)ctx->kset_result;
            __builtin_memset(ctx->kset_result, 0, 16);
            *status = 2;
        } else {
            if (g_encdec_debug > 0)
                console_puts("EdecKset NG.\n");
            u16 *status = (u16 *)ctx->kset_result;
            __builtin_memset(ctx->kset_result, 0, 16);
            *status = 3;
        }
        ctx->kgen_busy = 0;
        ctx->command = 0;
        sub_274814(ctx->client, ctx->tag, ctx->status);
        break;
    case 136:
        ctx->command = 0;
        sub_274814(ctx->client, ctx->tag, ctx->status);
        break;
    case 137:
        ctx->command = 0;
        sub_274814(ctx->client, ctx->tag, ctx->status);
        break;
    default:
        ctx->command = 0;
        break;
    }
    spin_lock::guard g(&context->lock);
    ctx->queue[ctx->queue_index].state = 1;
    run_queue(drv, context);
}
