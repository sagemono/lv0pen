#include "ux_spu_thread.h"

u64 *vm_find_segment(u64 vm, u64 ea);
u8 vm_is_mapped(u64 vm, u64 ea);

extern int g_sig_spu_fault;

void spu_class1_handler::reset()
{
}

void spu_class1_handler::handle()
{
    u64 stat = 0;
    u64 vm = ((u64 *)m_process->m_vm)[3];
    kernel_get_spe_interrupt_status(m_spu, 1, &stat);
    u64 dar = 0;
    kernel_spe_shadow_word(m_spu, 1568, &dar);
    if (stat == 1) {
        u64 *seg = vm_find_segment(vm, dar);
        if (seg == (u64 *)-1 || ((seg[0] << 36) >> 63) != 1)
            goto fault;
        core_spu_load_slb(m_spu, 0, 0, (dar & ~0xFFFFFFFUL) | 0x8000000,
                          (seg[1] << 16 >> 16) & ~0xFFFUL);
    } else if (stat == 2) {
        if (!vm_is_mapped(vm, dar))
            goto fault;
    }
    kernel_clear_spe_interrupt_status(m_spu, 1, stat);
    kernel_spe_write_priv2(m_spu, 12288, 1UL << 32);
    return;
fault:
    m_process->signal(g_sig_spu_fault);
    kernel_clear_spe_interrupt_status(m_spu, 1, stat);
}

spu_class1_handler::~spu_class1_handler()
{
}

spu_class1_handler::spu_class1_handler(u64 spu)
    : ux_irq_thread(0)
{
    m_spu = spu;
    m_outlet = 0;
    if (m_status != 0)
        return;
    m_process = current_pthread()->m_process;
    if (kernel_get_spe_irq_outlet(m_spu, 1, &m_outlet) != 0) {
        m_status = -65536;
        return;
    }
    if (core_irq_connect(63 - m_slot, m_outlet) != 0) {
        m_status = 13;
        return;
    }
    if (kernel_set_spe_interrupt_mask(m_spu, 1, 3) != 0) {
        m_status = -65536;
        return;
    }
    m_status = 0;
}

struct pmpi_frame;
typedef int (*pmpi_handler)(pmpi_frame *f);
extern pmpi_handler g_pmpi_handlers[256];
extern bool g_pmpi_handlers_ready;
int pmpi_not_supported(pmpi_frame *f);

struct ux_syscall;
int sys_spu_set_timer(ux_syscall *f);
int sys_spu_destroy(ux_syscall *f);
long sys_spu_write_ls(ux_syscall *f);
long sys_spu_read_ls(ux_syscall *f);
long sys_spu_destroy_raw(ux_syscall *f);
int sys_spu_create(ux_syscall *f);
long sys_spu_start(ux_syscall *f);
int sys_spu_get_mailbox(ux_syscall *f);
long sys_spu_start_isolated(ux_syscall *f);
long sys_spu_start_args(ux_syscall *f);
long sys_load_image(ux_syscall *f);

struct spu_pmpi_call {
    int number;
    pmpi_handler handler;
};

static spu_pmpi_call s_spu_pmpi_calls[] = {
    { 64, (pmpi_handler)sys_spu_create },
    { 65, (pmpi_handler)sys_spu_destroy },
    { 66, (pmpi_handler)sys_spu_start_args },
    { 67, (pmpi_handler)sys_spu_start_isolated },
    { 68, (pmpi_handler)sys_spu_destroy_raw },
    { 69, (pmpi_handler)sys_spu_get_mailbox },
    { 70, (pmpi_handler)sys_spu_read_ls },
    { 71, (pmpi_handler)sys_spu_write_ls },
    { 74, (pmpi_handler)sys_spu_start },
    { 75, (pmpi_handler)sys_spu_set_timer },
    { 76, (pmpi_handler)sys_load_image },
};

namespace {
struct spu_pmpi_registry {
    spu_pmpi_registry()
    {
        if (!g_pmpi_handlers_ready) {
            for (int i = 0; i < 256; i++)
                g_pmpi_handlers[i] = pmpi_not_supported;
            g_pmpi_handlers_ready = 1;
        }
        for (unsigned int i = 0; i < sizeof s_spu_pmpi_calls / sizeof s_spu_pmpi_calls[0]; i++)
            g_pmpi_handlers[s_spu_pmpi_calls[i].number] = s_spu_pmpi_calls[i].handler;
    }
};
spu_pmpi_registry s_spu_pmpi_registry;
}
