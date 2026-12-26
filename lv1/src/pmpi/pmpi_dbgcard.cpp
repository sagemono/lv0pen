#include "pmpi_fs.h"

extern u64 g_iosys_unit_count;
namespace {
struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};
iosys_unit s_iosys_unit;
}

int pmpi_console_map(pmpi_frame *f)
{
    u64 bits[4];
    int rc = kernel_console_map(f->gpr[3], f->gpr[4], bits);
    if (rc == 0) {
        f->gpr[4] = bits[0];
        f->gpr[5] = bits[1];
        f->gpr[6] = bits[2];
        f->gpr[7] = bits[3];
    }
    f->gpr[3] = rc;
    return rc;
}

int pmpi_dbgcard_read(pmpi_frame *f)
{
    u64 done = 0;
    u64 rc = kernel_dbgcard_read(f->gpr[3], f->gpr[4], 0, 0, f->gpr[5], f->gpr[6], f->gpr[7], &done);
    if (rc == 0)
        f->gpr[4] = done;
    f->gpr[3] = rc;
    return rc;
}

int pmpi_dbgcard_get(pmpi_frame *f)
{
    u64 v = 0;
    u64 rc = kernel_dbgcard_get(f->gpr[3], f->gpr[4], 0, 0, 3, &v);
    if (rc == 0)
        f->gpr[4] = v;
    f->gpr[3] = rc;
    return rc;
}

int pmpi_dbgcard_write(pmpi_frame *f)
{
    u64 done = 0;
    u64 rc = kernel_dbgcard_write(f->gpr[3], f->gpr[4], 0, 0, f->gpr[5], f->gpr[6], f->gpr[7], &done);
    if (rc == 0)
        f->gpr[4] = done;
    f->gpr[3] = rc;
    return rc;
}

int pmpi_dbgcard_receive(pmpi_frame *f)
{
    char buf[512];
    u64 uaddr = f->gpr[4];
    u64 size = f->gpr[5];
    u64 rc = kernel_dbgcard_receive(1, f->gpr[3], (u64)buf, sizeof buf);
    if (rc == 0) {
        buf[sizeof buf - 1] = 0;
        u64 n = ux_strlen(buf) + 1;
        if (size < n) {
            n = size;
            buf[size - 1] = 0;
        }
        if (current_pthread()->m_process->copy_user(uaddr, buf, n, 1, 1, 0) != 0) {
            f->gpr[3] = -5;
            return -5;
        }
        f->gpr[4] = ux_strlen(buf);
    }
    f->gpr[3] = rc;
    return rc;
}

static inline int copy_path(u64 upath, u64 path)
{
    long rc = current_pthread()->m_process->copy_user(upath, (char *)path, 512, 1, 0, 0);
    if (rc != 0)
        return rc;
    return ux_path_valid((char *)path) ? 0 : -7;
}

static inline int finish(pmpi_frame *f, long rc)
{
    f->gpr[3] = rc;
    return rc;
}

int pmpi_dbgcard_write_path(pmpi_frame *f)
{
    char path[512];
    int rc = copy_path(f->gpr[4], (u64)path);
    if (rc != 0)
        return finish(f, rc);
    u64 done = 0;
    u64 r = kernel_dbgcard_write(f->gpr[3], (u64)path, f->gpr[5], 1, f->gpr[6], f->gpr[7], f->gpr[8],
                       &done);
    if (r == 0)
        f->gpr[4] = done;
    return finish(f, r);
}

int pmpi_dbgcard_read_path(pmpi_frame *f)
{
    char path[512];
    int rc = copy_path(f->gpr[4], (u64)path);
    if (rc != 0)
        return finish(f, rc);
    u64 done = 0;
    u64 r = kernel_dbgcard_read(f->gpr[3], (u64)path, f->gpr[5], 1, f->gpr[6], f->gpr[7], f->gpr[8],
                       &done);
    if (r == 0)
        f->gpr[4] = done;
    return finish(f, r);
}

int pmpi_dbgcard_get_path(pmpi_frame *f)
{
    char path[512];
    int rc = copy_path(f->gpr[4], (u64)path);
    if (rc != 0)
        return finish(f, rc);
    u64 v = 0;
    u64 r = kernel_dbgcard_get(f->gpr[3], (u64)path, f->gpr[5], 1, 3, &v);
    if (r == 0)
        f->gpr[4] = v;
    return finish(f, r);
}
