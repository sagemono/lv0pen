#include "pmpi_fs.h"

int pmpi_construct_virtual_uart(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    u64 port = f->gpr[4];
    u64 size = f->gpr[5];
    char *path = g_ux_path;
    path[0] = 0;
    ux_strlcat(path, "/proc/partitions/", 512);
    ux_strlcat(path, ux_ultoa(lpar, 10), 512);
    ux_strlcat(path, "/vuart/", 512);
    fs_node *n = 0;
    int rc = fs_core::instance()->namei(path, &n, 0);
    if (rc == -3) {
        f->gpr[3] = -6;
        return -6;
    }
    if (rc != 0) {
        rc = rc == -9 ? -2 : -32768;
        f->gpr[3] = rc;
        return rc;
    }
    fs_dir *dir = (fs_dir *)n;
    hv_vuart_file *v = new (std::nothrow) hv_vuart_file(ux_ultoa(port, 10), size, lpar, port);
    rc = fs_node_status(v);
    if (rc == 11) {
        f->gpr[3] = -7;
        return -7;
    }
    if (rc == 13) {
        f->gpr[3] = -2;
        return -2;
    }
    if (rc != 0) {
        f->gpr[3] = -32768;
        return -32768;
    }
    rc = dir->add(v);
    if (rc == 11) {
        f->gpr[3] = -7;
        delete v;
        return -7;
    }
    if (rc == 13) {
        f->gpr[3] = -2;
        delete v;
        return -2;
    }
    if (rc != 0) {
        f->gpr[3] = -32768;
        delete v;
        return -32768;
    }
    rc = create_virtual_uart_port(lpar, port, size);
    f->gpr[3] = rc;
    if (rc != 0)
        delete v;
    return rc;
}

int pmpi_destruct_virtual_uart(pmpi_frame *f)
{
    u64 lpar = f->gpr[3];
    u64 port = f->gpr[4];
    u64 rc = disconnect_virtual_uart(lpar, port);
    if (rc == 0) {
        fs_node *n = 0;
        char *path = g_ux_path;
        path[0] = 0;
        ux_strlcat(path, "/proc/partitions/", 512);
        ux_strlcat(path, ux_ultoa(lpar, 10), 512);
        ux_strlcat(path, "/vuart/", 512);
        if (fs_core::instance()->namei(path, &n, 0) != 0)
            UX_ERROR("../src/PMPI/vuart.cc", 164, "couldn't namei \"%s\" to inode\n", path);
        fs_dir *dir = (fs_dir *)n;
        ux_strlcat(path, ux_ultoa(port, 10), 512);
        fs_core::instance()->namei(path, &n, 0);
        n->orphan();
        dir->remove(n);
    }
    f->gpr[3] = rc;
    return rc;
}

int pmpi_system_power_off(pmpi_frame *f)
{
    kernel_system_power_off();
    return 0;
}

int pmpi_call_53(pmpi_frame *f)
{
    return f->gpr[3] = kernel_rsx_slot_release(f->gpr[3]);
}

int pmpi_call_52(pmpi_frame *f)
{
    return f->gpr[3] = kernel_rsx_slot_assign(f->gpr[3], f->gpr[4]);
}
