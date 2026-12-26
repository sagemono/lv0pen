#include "pmpi.h"
#include "loader_param.h"

struct pmpi_call {
    int number;
    pmpi_handler handler;
};

int pmpi_allocate_memory(pmpi_frame *f);
int pmpi_release_memory(pmpi_frame *f);
int pmpi_query_region(pmpi_frame *f);
int pmpi_translate(pmpi_frame *f);
int pmpi_construct_logical_partition(pmpi_frame *f);
int pmpi_destruct_logical_partition(pmpi_frame *f);
int pmpi_get_partition_state(pmpi_frame *f);
int pmpi_start_logical_partition(pmpi_frame *f);
long pmpi_start_logical_ppe(pmpi_frame *f);
int pmpi_construct_logical_ppe(pmpi_frame *f);
int pmpi_create_repository_node(pmpi_frame *f);
int pmpi_get_repository_node_value(pmpi_frame *f);
int pmpi_remove_repository_node(pmpi_frame *f);
int pmpi_modify_repository_node_value(pmpi_frame *f);
int pmpi_console_map(pmpi_frame *f);
int pmpi_dbgcard_get(pmpi_frame *f);
int pmpi_dbgcard_read(pmpi_frame *f);
int pmpi_dbgcard_write(pmpi_frame *f);
int pmpi_dbgcard_get_path(pmpi_frame *f);
int pmpi_dbgcard_read_path(pmpi_frame *f);
int pmpi_dbgcard_write_path(pmpi_frame *f);
int pmpi_dbgcard_receive(pmpi_frame *f);
int pmpi_set_thread_mode(pmpi_frame *f);
int pmpi_context_state(pmpi_frame *f);
int pmpi_system_reboot(pmpi_frame *f);
int pmpi_construct_event_handler(pmpi_frame *f);
int pmpi_create_time_variable(pmpi_frame *f);
int pmpi_set_time_variable(pmpi_frame *f);
int pmpi_set_execution_plan(pmpi_frame *f);
int pmpi_ras_detect(pmpi_frame *f);
int pmpi_system_power_off(pmpi_frame *f);
int pmpi_call_52(pmpi_frame *f);
int pmpi_call_53(pmpi_frame *f);
int pmpi_read_bp_words(pmpi_frame *f);
int pmpi_exchange_bp_words(pmpi_frame *f);
int pmpi_construct_virtual_uart(pmpi_frame *f);
int pmpi_destruct_virtual_uart(pmpi_frame *f);
int pmpi_connect_virtual_uarts(pmpi_frame *f);
int lv1_ioctl(pmpi_frame *f);
int pmpi_system_shutdown(pmpi_frame *f);
int pmpi_call_55(pmpi_frame *f);
int pmpi_call_56(pmpi_frame *f);
int pmpi_console_poll(pmpi_frame *f);
int pmpi_set_guest_os_mode(pmpi_frame *f);
int pmpi_set_lpar_flag99(pmpi_frame *f);
int pmpi_move_pages_in(pmpi_frame *f);
int pmpi_move_pages_out(pmpi_frame *f);
int pmpi_call_137(pmpi_frame *f);
int pmpi_call_138(pmpi_frame *f);

static pmpi_call s_pmpi_calls[] = {
    { 0, pmpi_allocate_memory },
    { 14, pmpi_release_memory },
    { 1, pmpi_query_region },
    { 2, pmpi_translate },
    { 9, pmpi_construct_logical_partition },
    { 37, pmpi_destruct_logical_partition },
    { 38, pmpi_get_partition_state },
    { 36, pmpi_start_logical_partition },
    { 7, (pmpi_handler)pmpi_start_logical_ppe },
    { 5, pmpi_construct_logical_ppe },
    { 192, pmpi_create_repository_node },
    { 193, pmpi_get_repository_node_value },
    { 195, pmpi_remove_repository_node },
    { 194, pmpi_modify_repository_node_value },
    { 10, pmpi_console_map },
    { 11, pmpi_dbgcard_get },
    { 12, pmpi_dbgcard_read },
    { 13, pmpi_dbgcard_write },
    { 41, pmpi_dbgcard_get_path },
    { 42, pmpi_dbgcard_read_path },
    { 43, pmpi_dbgcard_write_path },
    { 51, pmpi_dbgcard_receive },
    { 127, pmpi_set_thread_mode },
    { 128, pmpi_context_state },
    { 129, pmpi_system_reboot },
    { 26, pmpi_construct_event_handler },
    { 44, pmpi_create_time_variable },
    { 45, pmpi_set_time_variable },
    { 46, pmpi_set_execution_plan },
    { 191, pmpi_ras_detect },
    { 50, pmpi_system_power_off },
    { 52, pmpi_call_52 },
    { 53, pmpi_call_53 },
    { 208, pmpi_read_bp_words },
    { 209, pmpi_exchange_bp_words },
    { 132, pmpi_construct_virtual_uart },
    { 133, pmpi_destruct_virtual_uart },
    { 134, pmpi_connect_virtual_uarts },
    { 190, lv1_ioctl },
    { 54, pmpi_system_shutdown },
    { 55, pmpi_call_55 },
    { 56, pmpi_call_56 },
    { 57, pmpi_console_poll },
    { 83, pmpi_set_guest_os_mode },
    { 136, pmpi_set_lpar_flag99 },
    { 58, pmpi_move_pages_in },
    { 59, pmpi_move_pages_out },
    { 137, pmpi_call_137 },
    { 138, pmpi_call_138 },
};

int pmpi_not_supported(pmpi_frame *f);

pmpi_handler g_pmpi_handlers[256];
bool g_pmpi_handlers_ready;

namespace {
struct pmpi_registry {
    pmpi_registry()
    {
        if (!g_pmpi_handlers_ready) {
            for (int i = 0; i < 256; i++)
                g_pmpi_handlers[i] = pmpi_not_supported;
            g_pmpi_handlers_ready = 1;
        }
        for (unsigned int i = 0; i < sizeof s_pmpi_calls / sizeof s_pmpi_calls[0]; i++)
            g_pmpi_handlers[s_pmpi_calls[i].number] = s_pmpi_calls[i].handler;
    }
};
pmpi_registry s_pmpi_registry;
}

int pmpi_dispatch(pmpi_frame *f)
{
    u64 n = f->gpr[11];
    int rc = -20;
    if (n > 0xFFFF) {
        int call = n - 0x10000;
        if (call <= 255)
            rc = g_pmpi_handlers[call](f);
    }
    return rc;
}

int pmpi_not_supported(pmpi_frame *f)
{
    f->gpr[3] = -20;
    return -20;
}

int pmpi_set_execution_plan(pmpi_frame *f)
{
    return f->gpr[3] = set_execution_plan_kernel(f->gpr[3]);
}

int pmpi_set_time_variable(pmpi_frame *f)
{
    return f->gpr[3] = set_time_variable_kernel(f->gpr[3], f->gpr[4], f->gpr[5], f->gpr[6]);
}

int pmpi_create_time_variable(pmpi_frame *f)
{
    return f->gpr[3] = create_time_variable_kernel(f->gpr[3], f->gpr[4], &f->gpr[4]);
}

int pmpi_ras_detect(pmpi_frame *f)
{
    kernel_ras_detect();
    return 0;
}

int pmpi_exchange_bp_words(pmpi_frame *f)
{
    u64 area = bp_base(loader_params());
    u64 in[4] = { f->gpr[7], f->gpr[8], f->gpr[9], f->gpr[10] };
    long rc;
    for (u32 i = 0; i < 4; i++) {
        u64 offset = f->gpr[(u32)(6 - i)];
        u32 at = 7 - i;
        if (offset == 0)
            f->gpr[at] = offset;
        else {
            if (offset - 0x9800 > 0x8F) {
                rc = -17;
                goto out;
            }
            u64 *word = (u64 *)(area + (offset + 0x500000));
            f->gpr[at] = *word;
            *word = in[(u32)(3 - i)];
        }
    }
    rc = 0;
out:
    f->gpr[3] = rc;
    return rc;
}

int pmpi_read_bp_words(pmpi_frame *f)
{
    u64 area = bp_base(loader_params());
    long rc;
    for (u32 i = 0; i < 4; i++) {
        u64 offset = f->gpr[(u32)(6 - i)];
        u32 at = 7 - i;
        if (offset == 0)
            f->gpr[at] = offset;
        else {
            if (offset - 0x9800 > 0x8F) {
                rc = -17;
                goto out;
            }
            f->gpr[at] = *(u64 *)(offset + area + 0x500000);
        }
    }
    rc = 0;
out:
    f->gpr[3] = rc;
    return rc;
}

int pmpi_connect_virtual_uarts(pmpi_frame *f)
{
    return f->gpr[3] = connect_virtual_uarts(f->gpr[3], f->gpr[4], f->gpr[5], f->gpr[6]);
}
