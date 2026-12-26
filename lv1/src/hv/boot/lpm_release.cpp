#include "heap.h"
#include "cellos_std.h"
#include "loader_param.h"
#include "unit_static.h"

extern char __lpm_start[], __lpm_end[];

void unregister_hvcall(int number);

void *lpm_entry();
void lpm_start(void *e);

void lpm_release()
{
    unregister_hvcall(140);
    unregister_hvcall(141);
    unregister_hvcall(142);
    unregister_hvcall(143);
    unregister_hvcall(144);
    unregister_hvcall(145);
    unregister_hvcall(146);
    unregister_hvcall(147);
    unregister_hvcall(148);
    unregister_hvcall(149);
    unregister_hvcall(150);
    unregister_hvcall(151);
    unregister_hvcall(152);
    unregister_hvcall(153);
    unregister_hvcall(154);
    unregister_hvcall(155);
    unregister_hvcall(156);
    unregister_hvcall(157);
    unregister_hvcall(243);
    u64 end = (u64)__lpm_end;
    u64 start = (u64)__lpm_start;
    u64 size = end - start;
    bool empty = size == 0;
    bool none = empty;
    if (none)
        return;
    stockpile *pool = cpu_page_pool(cpu_id());
    memset_stub((void *)start, 0, size);
    pool->add_range(start, end);
}

void lpm_init()
{
    lpm_start(lpm_entry());
}

int lpm_memory_ok()
{
    return memory_size(loader_params()) > 0x1FFFFFFFUL;
}
