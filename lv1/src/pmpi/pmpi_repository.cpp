#include "pmpi.h"

extern u64 g_iosys_unit_count;
namespace {
struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};
iosys_unit s_iosys_unit;
}

int pmpi_create_repository_node(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    pmpi_repository_name n(f->gpr[4], f->gpr[5], f->gpr[6], f->gpr[7]);
    pmpi_repository_value v(f->gpr[8], f->gpr[9]);
    return f->gpr[3] = kernel_repository_create_node(lpar, &n, &v);
}

int pmpi_get_repository_node_value(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    pmpi_repository_name n(f->gpr[4], f->gpr[5], f->gpr[6], f->gpr[7]);
    pmpi_repository_value v;
    u64 rc = kernel_lpar_repository_get(lpar, &n, &v);
    f->gpr[3] = rc;
    if (rc == 0) {
        f->gpr[4] = v.data[0];
        f->gpr[5] = v.data[1];
    }
    return rc;
}

int pmpi_modify_repository_node_value(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    pmpi_repository_name n(f->gpr[4], f->gpr[5], f->gpr[6], f->gpr[7]);
    pmpi_repository_value v(f->gpr[8], f->gpr[9]);
    return f->gpr[3] = kernel_repository_modify_node_value(lpar, &n, &v);
}

int pmpi_remove_repository_node(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    pmpi_repository_name n(f->gpr[4], f->gpr[5], f->gpr[6], f->gpr[7]);
    return f->gpr[3] = kernel_repository_remove_node(lpar, &n);
}
