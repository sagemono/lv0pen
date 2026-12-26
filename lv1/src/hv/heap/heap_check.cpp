#include "loader_param.h"
#include "console.h"
#include "unit_static.h"

u64 heap_check_param()
{
    u64 v = 0;
    loader_param_table *t = loader_params();
    if (t != 0)
        loader_param_get(t, "lv1.heap.check", &v);
    return v;
}

void check_allocation_size(u64 size, u64 order, int heap)
{
    u64 limit = 1UL << order;
    if (__builtin_expect(order == 0, 0) || size <= limit)
        return;
    console_puts("\n[ WARNIG ]\n");
    console_puts("The allocation size from the heap (");
    g_console.set_base(16);
    put_long(heap);
    console_puts(") exceeds ");
    g_console.set_base(10);
    put_long(limit);
    console_puts(" bytes: 0x");
    g_console.set_base(16);
    put_long(size);
    console_puts("\n");
    print_cpu_state();
}
