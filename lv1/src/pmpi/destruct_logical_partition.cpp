#include "pmpi_fs.h"

extern u64 g_iosys_unit_count;
namespace {
struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};
iosys_unit s_iosys_unit;
}

int pmpi_destruct_logical_partition(pmpi_frame *f)
{
    u64 id = f->gpr[3];
    int rc = kernel_stop_lpar(id);
    if (rc == 0) {
        fs_node *n = 0;
        char *path = g_ux_path;
        path[0] = 0;
        ux_strlcat(path, "/proc/partitions/", 512);
        if (fs_core::instance()->namei(path, &n, 0) != 0)
            UX_ERROR("../src/PMPI/destruct_logical_partition.cc", 48,
                     "couldn't namei \"%s\" to inode\n", path);
        fs_dir *partitions = (fs_dir *)n;
        ux_strlcat(path, ux_ultoa(id, 10), 512);
        rc = fs_core::instance()->namei(path, &n, 0);
        if (rc != 0)
            UX_ERROR("../src/PMPI/destruct_logical_partition.cc", 60,
                     "couldn't namei \"%s\" to inode\n", path);
        n->orphan();
        partitions->remove(n);
    }
    f->gpr[3] = rc;
    return rc;
}

int pmpi_get_partition_state(pmpi_frame *f)
{
    u64 running = 0, arg = 0;
    u64 rc = kernel_lpar_state(f->gpr[3], &running, &arg);
    f->gpr[4] = running;
    f->gpr[3] = rc;
    f->gpr[5] = arg;
    return rc;
}

int pmpi_start_logical_partition(pmpi_frame *f)
{
    int rc = kernel_start_lpar(f->gpr[3], (void *)f->gpr[4]);
    f->gpr[3] = rc;
    return rc;
}

long pmpi_start_logical_ppe(pmpi_frame *f)
{
    return f->gpr[3] = start_logical_ppe_kernel(f->gpr[3], f->gpr[4], f->gpr[5]);
}

int pmpi_construct_logical_ppe(pmpi_frame *f)
{
    u64 id;
    int rc = construct_logical_ppe_kernel(f->gpr[3], f->gpr[4], f->gpr[5], f->gpr[6], &id);
    if (rc == 0)
        f->gpr[4] = id;
    f->gpr[3] = rc;
    return rc;
}
