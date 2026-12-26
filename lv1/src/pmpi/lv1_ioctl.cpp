#include "pmpi.h"
#include "heap.h"
#include "console.h"
#include "ux_process.h"

int ux_process_info(u64, u64 *cmd, u64 *arg, u64 *a0, u64 *a1, u64 *a2, u64 *a3,
                    u64 *a4);

static inline void put_dec(long v)
{
    g_console.set_base(10);
    put_long(v);
}

int lv1_ioctl(pmpi_frame *f)
{
    u64 request = f->gpr[3];
    u64 verbose = f->gpr[4];
    if (request == 0) {
        budget *b = cpu_page_pool(0)->m_budget;
        u64 used = b->used;
        u64 residual = b->residual;
        u64 total[2], free[2];
        for (unsigned int i = 0; i < 2; i++)
            kernel_heap_statistics(i, &total[i], &free[i]);
        f->gpr[4] = residual;
        f->gpr[5] = used;
        f->gpr[6] = total[0];
        f->gpr[7] = free[0];
        f->gpr[8] = total[1];
        f->gpr[9] = free[1];
        f->gpr[10] = 0;
        if (verbose != 0) {
            u64 cmd = 0, count = 0, ids = 0;
            ux_process_info(0, &cmd, &count, &ids, 0, 0, 0, 0);
            console_puts("proc_num = ");
            put_dec(count);
            console_puts(", ");
            console_puts("proc_ids = ");
            g_console.set_base(16);
            put_long(ids);
            console_puts("\n");
            u64 page = g_page_size;
            u64 sum0 = 0, sum1 = 0, sum2 = 0, sum3 = 0, sum4 = 0;
            for (int pid = 0; pid < 64; pid++, ids >>= 1) {
                if ((ids & 1) == 0)
                    continue;
                u64 arg = pid, v0 = 0, v1 = 1, v2 = 2, v3 = 3, v4 = 4;
                cmd = 2;
                ux_process_info(0, &cmd, &arg, &v0, &v1, &v2, &v3, &v4);
                put_dec(arg);
                console_puts(": ");
                put_dec(v0);
                console_puts(", ");
                put_dec(v1);
                console_puts("(");
                put_dec(v3);
                console_puts("), ");
                put_dec(v2);
                console_puts("(");
                put_dec(v4);
                console_puts("), ");
                put_dec(v0 * page);
                console_puts(", ");
                put_dec(v1 * page);
                console_puts("(");
                put_dec(v3 * page);
                console_puts(")\n");
                sum0 += v0;
                sum2 += v2;
                sum1 += v1;
                sum4 += v4;
                sum3 += v3;
            }
            console_puts("=====================================================\n");
            put_dec(sum0);
            console_puts(", ");
            put_dec(sum1);
            console_puts("(");
            put_dec(sum3);
            console_puts("), ");
            put_dec(sum2);
            console_puts("(");
            put_dec(sum4);
            console_puts("), ");
            put_dec(sum0 * page);
            console_puts(", ");
            put_dec(sum1 * page);
            console_puts("(");
            put_dec(sum3 * page);
            console_puts(")\n");
        }
    } else if (request == 10)
        f->gpr[3] = ux_process_info(10, &f->gpr[4], &f->gpr[5], &f->gpr[6], &f->gpr[7],
                                    &f->gpr[8], &f->gpr[9], &f->gpr[10]);
    else
        console_puts("lv1_ioctl: not supported request\n");
    return 0;
}

int pmpi_system_shutdown(pmpi_frame *f)
{
    kernel_system_shutdown(f->gpr[3], f->gpr[4], f->gpr[5], f->gpr[6]);
    return 0;
}

int pmpi_call_56(pmpi_frame *f)
{
    return f->gpr[3] = kernel_bus_destroy(f->gpr[3], f->gpr[4]);
}

int pmpi_call_55(pmpi_frame *f)
{
    return f->gpr[3] = kernel_bus_create(f->gpr[3]);
}

int pmpi_console_poll(pmpi_frame *f)
{
    return f->gpr[3] = kernel_console_poll(f->gpr[3]);
}

int pmpi_set_guest_os_mode(pmpi_frame *f)
{
    pmi_set_guest_os_mode(f->gpr[3]);
    return 0;
}

int pmpi_call_138(pmpi_frame *f)
{
    sub_20FAFC(0, 3, 0, 0, 0, 0);
    f->gpr[3] = 0;
    return 0;
}

int pmpi_call_137(pmpi_frame *f)
{
    sub_20FAFC(0, 2, 0, 0, 0, 0);
    f->gpr[3] = 0;
    return 0;
}

int pmpi_set_lpar_flag99(pmpi_frame *f)
{
    return f->gpr[3] = kernel_lpar_set_flag99(f->gpr[3]);
}

int pmpi_move_pages_out(pmpi_frame *f)
{
    int rc = kernel_move_pages(1, 0, f->gpr[3]);
    f->gpr[3] = rc;
    return rc;
}

int pmpi_move_pages_in(pmpi_frame *f)
{
    int rc = kernel_move_pages(0, 1, f->gpr[3]);
    f->gpr[3] = rc;
    return rc;
}
