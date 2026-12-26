#include "pmpi.h"

int pmpi_release_memory(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    u64 address = f->gpr[4];
    if (lpar == 1) {
        f->gpr[3] = -15;
        return -15;
    }
    int rc = kernel_release_partition_memory(lpar, address);
    f->gpr[3] = rc;
    return rc;
}

int pmpi_allocate_memory(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    u64 size = f->gpr[4], page_size = f->gpr[5], flags = f->gpr[6], policy = f->gpr[7];
    if (lpar == 1) {
        f->gpr[3] = -15;
        return -15;
    }
    u64 address, id;
    int rc = kernel_allocate_partition_memory(lpar, size, page_size, flags, policy,
                                              &address, &id);
    if (rc == 0) {
        f->gpr[4] = address;
        f->gpr[5] = id;
    }
    f->gpr[3] = rc;
    return rc;
}

int pmpi_query_region(pmpi_frame *f)
{
    u64 base = 0, size = 0, translated = 0, page_shift = 0, flags = 0;
    long rc = kernel_query_region_of(f->gpr[3], f->gpr[4], &base, &size, &translated,
                                     &page_shift, &flags);
    if (rc == 0) {
        f->gpr[4] = base;
        f->gpr[5] = size;
        f->gpr[6] = translated;
        f->gpr[7] = page_shift;
        f->gpr[8] = flags;
    }
    f->gpr[3] = rc;
    return rc;
}

int pmpi_translate(pmpi_frame *f)
{
    u64 real;
    int rc = kernel_lpar_translate(f->gpr[3], f->gpr[4], &real);
    if (rc == 0)
        f->gpr[4] = real;
    f->gpr[3] = rc;
    return rc;
}
