#include "isolated_spe.h"
#include "hvcall.h"
#include "section.h"
#include "console.h"

extern "C" void *memcpy(void *, const void *, unsigned long) __asm__("_Z11memcpy_stubPvPKvm");

long set_access_table(const unsigned char *data, u64 size);

long core_load_image(u64 addr, u64 size)
{
    kernel_section s;
    return set_access_table((const unsigned char *)addr, size);
}

int core_spu_load_slb(u64 spu, u64 op, u64 index, u64 esid, u64 vsid)
{
    kernel_section s;
    return spe_slb_op(spu, op, index, esid, vsid);
}

int core_spu_set_timer(u64 spu, u64 ticks)
{
    kernel_section s;
    return kernel_spe_set_timer(spu, ticks);
}

int core_spu_destroy(u64 spu)
{
    kernel_section s;
    return kernel_spe_destroy(spu);
}

int core_spu_start(u64 spu, u64 entry)
{
    kernel_section s;
    iso_params a;
    a.type = 3;
    a.args[0] = entry;
    return kernel_spe_start_with(spu, a);
}

int core_spu_start_isolated(u64 spu, u64 a0, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6)
{
    kernel_section s;
    iso_params a;
    a.type = 2;
    a.args[0] = a0;
    a.args[1] = a1;
    a.args[2] = a2;
    a.args[3] = a3;
    a.args[4] = a4;
    a.args[5] = a5;
    a.args[6] = a6;
    return kernel_spe_start_with(spu, a);
}

int core_spu_start_args(u64 spu, u64 a0, u64 a1, u64 a2)
{
    kernel_section s;
    iso_params a;
    a.type = 1;
    a.args[2] = a2;
    a.args[1] = a1;
    a.args[0] = a0;
    return kernel_spe_start_with(spu, a);
}

int core_spu_create(u64 region, u64 page_shift, u64 *spu, u64 *ls, u64 *priv2, u64 *ps,
                    u64 *unused, u64 *shadow)
{
    kernel_section s;
    return construct_logical_spe(page_shift, page_shift, page_shift, page_shift, page_shift,
                                 region, 1, ls, priv2, ps, unused, shadow, spu);
}

int lv1_log_handler(const char *line)
{
    console_puts(line);
    return 0;
}
