#include "pmpi_fs.h"

int pmpi_construct_logical_partition(pmpi_frame *f)
{
    u64 a = f->gpr[3];
    u64 outlet = f->gpr[4];
    u64 id;
    current_pthread();
    fs_node *n = 0;
    if (fs_core::instance()->namei("/proc/partitions", &n, 0) == -9
        || ((fs_dir *)n)->m_count > 63) {
        f->gpr[3] = -2;
        return -2;
    }
    fs_dir *partitions = (fs_dir *)n;
    int rc = kernel_construct_lpar(a, outlet, &id);
    if (rc == 0) {
        char *name = ux_ultoa(id, 10);
        dev_dir *d = new (std::nothrow) dev_dir(name, 0, id);
        rc = fs_node_status(d);
        if (rc == 0) {
            partitions->add(d);
            f->gpr[4] = id;
        } else if (rc == 13) {
            UX_ERROR("../src/PMPI/construct_logical_partition.cc", 103,
                     "couldn't create /proc/partitions/<lpar>\n");
            kernel_stop_lpar(id);
        } else
            rc = -32768;
    }
    f->gpr[3] = rc;
    return rc;
}
