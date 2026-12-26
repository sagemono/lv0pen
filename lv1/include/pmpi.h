#ifndef LV1_PMPI_H
#define LV1_PMPI_H

#include "ux_runtime.h"
#include "cellos_std.h"

struct pmpi_frame {
    u64 m_hdr[2];
    u64 gpr[32];
};

typedef int (*pmpi_handler)(pmpi_frame *f);

u64 kernel_release_partition_memory(u64 lpar, u64 address);
u64 kernel_allocate_partition_memory(u64 lpar, u64 size, u64 shift, u64 kind, u64 flags,
                                     u64 *address, u64 *id);
long kernel_query_region_of(u64 lpar_id, u64 address, u64 *base, u64 *size,
                            u64 *translated, u64 *page_shift, u64 *flags);
u64 kernel_lpar_translate(u64 id, u64 address, u64 *real);
u64 kernel_construct_lpar(u64 a, u64 outlet_id, u64 *id);
u64 kernel_stop_lpar(u64 id);
u64 kernel_lpar_state(u64 id, u64 *running, u64 *arg);
u64 kernel_start_lpar(u64 id, void *arg);
u64 start_logical_ppe_kernel(u64 lpar_id, u64 ppe_id, u64 slot);
u64 construct_logical_ppe_kernel(u64 lpar_id, u64 rmo, u64 size, u64 cpu_set,
                                 u64 *id);
u64 kernel_console_map(u64 lpar_id, u64 base, u64 *bits);
u64 kernel_dbgcard_get(u64 kind, u64 a, u64 b, bool two, u64 what, u64 *v);
u64 kernel_dbgcard_receive(u64 kind, u64 a, u64 b, u64 c);
u64 kernel_dbgcard_write(u64 kind, u64 a, u64 b, bool two, u64 addr, u64 buf, u64 size,
                         u64 *done);
u64 kernel_dbgcard_read(u64 kind, u64 a, u64 b, bool two, u64 addr, u64 buf, u64 size,
                        u64 *done);
void set_thread_mode_kernel(u64 mode);
long context_state_kernel();
void kernel_system_reboot();
void kernel_system_power_off();
void kernel_ras_detect();
u64 set_execution_plan_kernel(u64 id);
u64 set_time_variable_kernel(u64 id, u64 slot, u64 member, u64 time);
u64 create_time_variable_kernel(u64 n, u64 m, u64 *id);
u64 connect_virtual_uarts(u64 lpar_id, u64 port, u64 other_id, u64 other_port);
u64 create_virtual_uart_port(u64 lpar_id, u64 port, u64 arg);
u64 disconnect_virtual_uart(u64 lpar_id, u64 port);
u64 kernel_rsx_slot_release(u64 a);
u64 kernel_rsx_slot_assign(u64 a, u64 b);
u64 kernel_bus_destroy(u64 a, u64 b);
u64 kernel_bus_create(u64 a);
u64 kernel_console_poll(u64 a);
void pmi_set_guest_os_mode(u64 mode);
void kernel_system_shutdown(u8 a, u8 b, u8 c, u32 reason);
u64 kernel_lpar_set_flag99(u64 id);
int kernel_move_pages(u64 from, u64 to, u64 order);
u64 kernel_heap_statistics(unsigned int which, u64 *a, u64 *b);
void sub_20FAFC(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f);

u64 kernel_console_read(u64 id, u64 n, void *dst, u64 *done);
u64 kernel_console_write(u64 id, u64 n, const void *src, u64 *done);
bool kernel_console_has_input(u64 id);
u64 kernel_destroy_logical_console(u64 id);
u64 kernel_console_getc(u64 id, int *ch);
u64 kernel_console_putc(u64 id, long ch);
int kernel_spe_write_ls(u64 id, u64 off, u32 value);
#ifdef SPU_SYSCALLS_UNIT
int kernel_spe_read_ls(u64 id, u64 off, u32 *value);
#else
int kernel_spe_read_ls(u64 id, u64 off, u64 *value);
#endif
int kernel_get_spe_interrupt_status(u64 id, u64 cls, u64 *out);
int kernel_set_spe_interrupt_mask(u64 id, u64 cls, u64 mask);
int kernel_clear_spe_interrupt_status(u64 id, u64 cls, u64 bits);
int kernel_get_spe_irq_outlet(u64 id, u64 cls, u64 *out);
int kernel_spe_shadow_word(u64 id, u64 unused, u64 *out);
int kernel_spe_write_priv2(u64 id, u64 reg, u64 value);
int kernel_spe_read_priv2(u64 id, u64 reg, u64 *value);
int kernel_destruct_logical_spe(u64 id);
int kernel_set_spe_transition_notifier(u64 id, u64 mask, u64 outlet);
u64 kernel_put_iopte(u64 bus, u64 address, u64 real, u64 ioid, u64 flags);
u64 kernel_allocate_io_segment(u64 bus, u64 size, u64 shift, u64 *out);
class vas;
vas *kernel_default_memory_region();

struct pmpi_repository_name {
    u64 id[4];

    pmpi_repository_name(u64 a, u64 b, u64 c, u64 d)
    {
        u64 t[4] = { a, b, c, d };
        memcpy(id, t, sizeof id);
    }
};
struct pmpi_repository_value {
    u32 lock;
    u64 data[2];

    pmpi_repository_value() : lock(0), data() { }
    pmpi_repository_value(u64 a, u64 b) : lock(0)
    {
        u64 t[2] = { a, b };
        memcpy(data, t, sizeof data);
    }
};
u64 kernel_repository_create_node(u64 lpar, pmpi_repository_name *n, pmpi_repository_value *v);
u64 kernel_lpar_repository_get(u64 lpar, pmpi_repository_name *n,
                               pmpi_repository_value *v);
u64 kernel_repository_modify_node_value(u64 lpar, pmpi_repository_name *n, pmpi_repository_value *v);
u64 kernel_repository_remove_node(u64 lpar, pmpi_repository_name *n);

extern char g_ux_path[512];

#endif
