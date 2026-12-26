#define SPU_SYSCALLS_UNIT
#include "ux_spu_thread.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

struct ux_syscall {
    u64 m_hdr[5];
    u64 arg[6];
};

u64 g_spu_timer_seconds;

int repository_get(int area, u64 *keys, u64 *out);

static inline spu_context *find_spu(u64 id)
{
    return static_cast<spu_context *>(
        (ux_resource *)current_pthread()->m_process->find_child(id, 2));
}

int sys_spu_set_timer(ux_syscall *f)
{
    g_spu_timer_seconds = f->arg[0];
    f->arg[0] = 0;
    return 0;
}

int sys_spu_destroy(ux_syscall *f)
{
    u64 id = f->arg[0];
    spu_context *c = find_spu(id);
    if (c == 0) {
        f->arg[0] = -6;
        return -6;
    }
    delete c;
    f->arg[0] = 0;
    return 0;
}

long sys_spu_write_ls(ux_syscall *f)
{
    long rc = kernel_spe_write_ls(f->arg[0], f->arg[1], (u32)f->arg[2]);
    f->arg[0] = rc;
    return rc;
}

long sys_spu_read_ls(ux_syscall *f)
{
    u32 v;
    long rc = kernel_spe_read_ls(f->arg[0], f->arg[1], &v);
    f->arg[0] = rc;
    if (rc == 0)
        f->arg[2] = v;
    return rc;
}

long sys_spu_destroy_raw(ux_syscall *f)
{
    long rc = core_spu_destroy(f->arg[0]);
    f->arg[0] = rc;
    return rc;
}

int sys_spu_create(ux_syscall *f)
{
    u64 region = (u64)kernel_default_memory_region();
    long shift = 63 - __builtin_clzl(g_page_size);
    u64 spu = 0, a0 = 0, a1 = 0, a2 = 0, a3 = 0, ls = 0;
    int rc = core_spu_create(region, shift, &spu, &a0, &a1, &a2, &a3, &ls);
    if (rc != 0) {
        f->arg[0] = rc;
        return rc;
    }
    spu_context *c = new (std::nothrow) spu_context(spu, a0, a1, a2, a3, ls);
    int status = ux_resource_status(c);
    if (status != 0) {
        if (status == 13) {
            f->arg[0] = -2;
            return -2;
        }
        f->arg[0] = -32768;
        return -32768;
    }
    f->arg[0] = 0;
    f->arg[1] = spu;
    f->arg[2] = c->m_ls_mapped;
    return 0;
}

long sys_spu_start(ux_syscall *f)
{
    u64 id = f->arg[0];
    u64 entry = f->arg[1];
    spu_context *c = find_spu(id);
    if (c == 0) {
        f->arg[0] = -6;
        return -6;
    }
    if (g_spu_timer_seconds == 0) {
        f->arg[0] = -16;
        return -16;
    }
    if (c->m_timer == 0) {
        spu_timer_handler *t = new (std::nothrow) spu_timer_handler(id, g_spu_timer_seconds);
        if (irq_thread_status(t) != 0) {
            f->arg[0] = -2;
            return -2;
        }
        c->set_timer(t);
    }
    long rc = core_spu_start(id, entry);
    f->arg[0] = rc;
    return rc;
}

int sys_spu_get_mailbox(ux_syscall *f)
{
    u64 id = f->arg[0];
    spu_context *c = find_spu(id);
    if (c == 0) {
        f->arg[0] = -6;
        return -6;
    }
    f->arg[0] = 0;
    f->arg[1] = c->mailbox();
    c->enable_mailbox();
    return 0;
}

long sys_spu_start_isolated(ux_syscall *f)
{
    u64 id = f->arg[0];
    u64 a0 = f->arg[1], a1 = f->arg[2], a2 = f->arg[3], a3 = f->arg[4], a4 = f->arg[5];
    Process *p = current_pthread()->m_process;
    spu_context *c = static_cast<spu_context *>((ux_resource *)p->find_child(id, 2));
    if (c == 0) {
        f->arg[0] = -6;
        return -6;
    }
    if (g_spu_timer_seconds == 0) {
        f->arg[0] = -16;
        return -16;
    }
    u64 keys[8] = { 0x73730000, 0x6C61696400000000UL, 1, 0,
                    0x73730000, 0x6C61696400000000UL, 1, 0 };
    u64 out[2] = { 0, 0 };
    if (repository_get(1, keys, out) != 0) {
        f->arg[0] = -16;
        return -16;
    }
    u64 laid = out[1];
    if (c->m_timer == 0) {
        spu_timer_handler *t = new (std::nothrow) spu_timer_handler(id, g_spu_timer_seconds);
        if (irq_thread_status(t) != 0) {
            f->arg[0] = -2;
            return -2;
        }
        c->set_timer(t);
    }
    c->prepare();
    long rc = core_spu_start_isolated(id, p->m_858, laid, a0, a1, a2, a3, a4);
    f->arg[0] = rc;
    return rc;
}

long sys_spu_start_args(ux_syscall *f)
{
    u64 id = f->arg[0];
    u64 a0 = f->arg[1], a1 = f->arg[2], a2 = f->arg[3];
    spu_context *c = find_spu(id);
    if (c == 0) {
        f->arg[0] = -6;
        return -6;
    }
    if (g_spu_timer_seconds == 0) {
        f->arg[0] = -16;
        return -16;
    }
    if (c->m_timer == 0) {
        spu_timer_handler *t = new (std::nothrow) spu_timer_handler(id, g_spu_timer_seconds);
        if (irq_thread_status(t) != 0) {
            f->arg[0] = -2;
            return -2;
        }
        c->set_timer(t);
    }
    c->prepare();
    long rc = core_spu_start_args(id, a0, a1, a2);
    f->arg[0] = rc;
    return rc;
}

u64 spu_context::mailbox()
{
    return m_mailbox;
}

void spu_context::set_timer(spu_timer_handler *t)
{
    m_timer = t;
}

void spu_context::prepare()
{
    m_class1->reset();
    m_class2->reset();
    if (m_timer != 0)
        irq_thread_release(m_timer);
}

void spu_context::enable_mailbox()
{
    m_class2->unmask(1);
}
