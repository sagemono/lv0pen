#include "ux_fs.h"

struct ux_syscall {
    u64 m_hdr[5];
    u64 arg[6];
};

u64 core_alloc_pages(int order);
void core_free_pages(u64 addr, int order);
int core_load_image(u64 addr, u64 size);

long sys_load_image(ux_syscall *f)
{
    u64 size = f->arg[1];
    u64 addr = f->arg[0];
    if (size == 0) {
        f->arg[0] = -5;
        return -5;
    }
    u64 order = 12;
    u64 bits = 64 - __builtin_clzl(size - 1);
    if (bits > 11)
        order = bits;
    u64 buf = core_alloc_pages(order);
    if (buf == 0) {
        f->arg[0] = -2;
        return -2;
    }
    int rc = current_pthread()->m_process->copy_user(addr, (char *)buf, size, 1, 0, 0);
    if (rc != 0) {
        core_free_pages(buf, order);
        long r = rc;
        f->arg[0] = r;
        return r;
    }
    rc = core_load_image(buf, size);
    if (rc != 0)
        core_free_pages(buf, order);
    f->arg[0] = rc;
    return rc;
}
