#define ENCDEC_DEVICE_UNIT
#include "encdec_device.h"
#include "console.h"
#include "cellos_std.h"
#include "iosys_raw.h"

u64 check_access(u64 lpar, u64 kind, u64 what, u64 how);

u32 encdec_device::key_index()
{
    return m_encdec->key_index();
}

u32 encdec_device::test_mode()
{
    return m_encdec->test_mode();
}

void sub_274814(void *client, u64 tag, u32 status)
{
    if (g_encdec_debug > 0) {
        console_puts("encdec_drive: request_complete tag:");
        put_long(tag);
        console_puts("ret:");
        put_long(status);
        console_puts("\n");
    }
    ((encdec_device *)client)->on_complete(tag, status);
}

int encdec_device::create_region_104(u64 addr, u32 size)
{
    spin_lock::guard g(&m_ctx.lock);
    return m_encdec->create_region_104(addr, size);
}

encdec_device::encdec_device(storage_manager *m, u64 dev)
    : storage_device(m, dev)
{
    if (g_encdec_debug > 0) {
        console_puts("encdec_device::encdec_device(). start device ID:");
        put_long(dev);
        console_puts("\n");
    }
    m_ioif = (u64)get_ioif();
    for (u32 i = 0; i < 32; i++)
        m_ctx.queue[i].state = 1;
    m_ctx.kgen_busy = 0;
    m_ctx.queue_index = 0;
    m_ctx.busy = 1;
    u64 clk;
    if ((u8)loader_param_get(loader_params(), "be.0.tb_clk", &clk)) {
        m_ctx.padb98 = clk / 1000000;
    } else {
        m_ctx.padb98 = 16;
        if (g_encdec_debug > 0) {
            console_puts("SYSTEM CLOCK Fail: Set:");
            put_long(m_ctx.padb98);
            console_puts("\n");
        }
    }
}

long encdec_device::v43()
{
    m_encdec = new (std::nothrow) encdec(m_ioif, 7, &m_ctx);
    if (m_encdec == 0) {
        if (g_encdec_debug > 0)
            console_puts("new SB_Encdec ERROR\n");
        return -2;
    }
    int rc = m_encdec->initialize();
    m_driver = new (std::nothrow) encdec_driver;
    if (m_driver == 0) {
        m_encdec->print("new EDEC_TP ERROR\n");
        if (m_encdec != 0)
            delete m_encdec;
        m_encdec = 0;
        return -2;
    }
    m_driver->m_device = m_encdec;
    m_driver->m_ctx = &m_ctx;
    m_ctx.client = this;
    m_ctx.device = m_encdec;
    m_ctx.driver = m_driver;
    set_n_blocks(0x7FFFFFFF);
    set_blk_size(2048);
    start();
    if (g_encdec_debug > 0) {
        console_puts("encdec_device::initialize end:");
        put_long(rc);
        console_puts(".\n");
    }
    return rc;
}

int encdec_device::create_region_88(u64 addr, u32 size)
{
    spin_lock::guard g(&m_ctx.lock);
    return m_encdec->create_region_88(addr, size);
}

int encdec_device::queue_storage(encdec_request *r)
{
    spin_lock::guard g(&m_ctx.lock);
    encdec_queue_entry *head = &m_ctx.queue[m_ctx.queue_index];
    if (head->state == 1) {
        head->state = 2;
        m_ctx.busy = 1;
        m_ctx.command = 134;
        m_ctx.current = r;
        m_ctx.saved_lbn = r->lbn;
        m_ctx.total = r->num;
        m_ctx.saved_usr_offset = r->usr_offset;
        m_ctx.saved_dsc_offset = r->dsc_offset;
        m_ctx.done = 0;
        r->num = r->num > 1008 ? 1008 : r->num;
        int rc;
        if (m_ctx.current->ss_io_count != 0) {
            rc = m_driver->edec_ss(m_ctx.current);
        } else if (m_ctx.current->xts != 0) {
            m_ctx.current->num = r->num > 256 ? 256 : r->num;
            rc = m_driver->edec_iv(m_ctx.current);
        } else {
            rc = m_driver->edec_dbuf(m_ctx.current);
        }
        if (rc != 0) {
            m_ctx.queue[m_ctx.queue_index].state = 1;
            m_ctx.command = 0;
        }
        return rc;
    }
    u32 i = m_ctx.queue_index;
    for (int n = 32; n != 0; n--) {
        encdec_queue_entry *e = &m_ctx.queue[i++];
        if (e->state == 1) {
            e->state = 0;
            e->cmd = 134;
            e->req = r;
            e->tag = 255;
            e->pad18 = 0;
            e->in = 0;
            e->in_len = 0;
            e->a30 = 0;
            e->out = 0;
            e->out_len = 0;
            e->a48 = 0;
            return 0;
        }
        if (i > 31)
            i = 0;
    }
    return -10;
}

long encdec_device::start_command(u64 lpar, u32 cmd, u64 cmd_addr, u32 cmd_size, u64 data_addr,
                                  u32 data_size, u64 *tag)
{
    u64 data_real = 0;
    u64 cmd_real = 0;
    spin_lock::guard g(&m_ctx.lock);
    u32 k = cmd - 129;
    if (k > 8 || ((1UL << k) & 0x1CF) == 0)
        return -17;
    u64 in = 0;
    if (cmd_size != 0) {
        if (translate_current(cmd_addr, cmd_size, &cmd_real) != 0)
            return -17;
        in = cmd_real;
    }
    u64 out = 0;
    if (data_size != 0) {
        if (translate_current(data_addr, data_size, &data_real) != 0)
            return -17;
        out = data_real;
    }
    if (check_access(lpar, 3, (u64)cmd << 32, 1) != 0)
        return -4;
    encdec_queue_entry *head = &m_ctx.queue[m_ctx.queue_index];
    if (head->state == 1) {
        m_ctx.queue[m_ctx.queue_index].state = 2;
    } else if (m_ctx.kgen_busy != 0 && cmd - 130 <= 2) {
        if (g_encdec_debug > 0) {
            console_puts("Encdec ioctl() Kset Seqence cmd:");
            g_console.set_base(16);
            put_long(cmd);
            console_puts("\n");
        }
    } else {
        u32 i = m_ctx.queue_index;
        for (int n = 32; n != 0; n--) {
            encdec_queue_entry *e = &m_ctx.queue[i];
            if (e->state == 1) {
                if (cmd == 129)
                    m_ctx.kgen_busy = 1;
                e->state = 0;
                e->cmd = cmd;
                e->req = 0;
                e->tag = *tag;
                e->pad18 = cmd_addr;
                e->in = (void *)in;
                e->in_len = cmd_size;
                e->a30 = data_addr;
                e->out = (void *)out;
                e->out_len = data_size;
                e->a48 = lpar;
                return 0;
            }
            if (++i > 31)
                i = 0;
        }
        return -9;
    }
    m_ctx.busy = 1;
    int rc;
    switch (cmd) {
    case 129:
        m_ctx.kgen_busy = 1;
        rc = m_driver->kgen1((u16 *)in, cmd_size, (u16 *)out, data_size);
        if (rc != 0) {
            m_ctx.kgen_busy = 0;
            m_ctx.queue[m_ctx.queue_index].state = 1;
        }
        sub_274814(this, *tag, rc);
        break;
    case 130:
        sub_274814(this, *tag, m_driver->kgen2((u16 *)in, cmd_size, (u16 *)out, data_size));
        break;
    case 131:
        m_ctx.command = 131;
        m_ctx.tag = *tag;
        rc = m_driver->kset(cmd_addr, (u16 *)in, cmd_size, data_addr, (u8 *)out, data_size, lpar);
        if (rc != 0) {
            m_ctx.command = 0;
            sub_274814(this, *tag, rc);
        }
        break;
    case 132:
        m_driver->kgen_flash();
        m_ctx.kgen_busy = 0;
        rc = 0;
        goto next;
    case 133:
        m_ctx.command = 133;
        m_ctx.tag = *tag;
        rc = m_driver->edec_param((u32 *)cmd_addr, cmd_size, data_addr, data_size, lpar);
        if (rc != 0) {
            m_ctx.queue[m_ctx.queue_index].state = 1;
            m_ctx.command = 0;
            sub_274814(this, *tag, rc);
        }
        break;
    case 135: {
        u32 st = 0x2050000;
        if (cmd_size == 4) {
            m_encdec->set_key_index(*(u32 *)in);
            st = 0;
        }
        sub_274814(this, *tag, st & 0x2050000);
        m_ctx.queue[m_ctx.queue_index].state = 1;
        encdec_driver::run_queue(m_driver, &m_ctx);
        break;
    }
    case 136:
        m_ctx.command = 136;
        m_ctx.tag = *tag;
        rc = m_driver->kgen_ss((u32 *)in, cmd_size, data_addr, data_size, lpar);
        if (rc != 0)
            goto failed;
        break;
    case 137:
        m_ctx.command = 137;
        m_ctx.tag = *tag;
        rc = m_driver->kgen_xts((u32 *)in, cmd_size, data_addr, data_size, lpar);
        if (rc != 0) {
        failed:
            m_ctx.command = 0;
        next:
            sub_274814(this, *tag, rc);
            m_ctx.queue[m_ctx.queue_index].state = 1;
            encdec_driver::run_queue(m_driver, &m_ctx);
        }
        break;
    }
    return 0;
}
