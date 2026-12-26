#include "ux_fs.h"

u64 do_mmap(u64 addr, u64 len, int prot, int flags, int fd, long offset, u64 addr_out)
{
    long rc;
    {
    u64 page;
    if (len - 1 > 0xFFFFFFF || (unsigned int)(prot - 1) > 2 || flags != 16
        || ((page = g_page_size) - 1 & offset) != 0) {
        rc = -11;
        goto out;
    }
    Process *p = current_pthread()->m_process;
    u64 old[2];
    if (p->copy_user(addr_out, (char *)old, 8, 8, 0, 0) != 0) {
        rc = -256;
        goto out;
    }
    fs_file *f = (fs_file *)p->get_file(fd);
    rc = -1;
    if (f != 0) {
        if (!f->can_map()) {
            rc = -8;
            goto out;
        }
        u64 max = f->m_io_max;
        if (offset < 0 || len + offset > max) {
            rc = -28;
            goto out;
        }
        int r = f->map(offset, len, prot, 16, &addr);
        switch (r) {
        case -5:
            rc = -8;
            goto out;
        case 0:
            break;
        case -20:
            rc = -32;
            goto out;
        default:
            rc = r;
            goto out;
        }
        ux_mem_stats *s = p->m_stats;
        if (s != 0) {
            s->pad8 += ((len + page - 1) & -page) / page;
            if (s->pad10 < s->pad8)
                s->pad10 = s->pad8;
        }
        rc = 0;
        if (p->copy_user(addr_out, (char *)&addr, 8, 8, 1, 0) != 0)
            rc = -256;
    }
    }
out:
    return rc;
}

int do_munmap(u64 addr, u64 len)
{
    if (len - 1 > 0xFFFFFFF)
        return -11;
    if (addr - 0xA0000000UL > 0xFFFFFFF)
        return -11;
    u64 page = g_page_size;
    if (((page - 1) & addr) != 0)
        return -11;
    Process *p = current_pthread()->m_process;
    u64 size = (len + page - 1) & -page;
    if (!p->region_is(addr, size))
        return -11;
    p->unmap_keep(addr, true);
    ux_mem_stats *s = p->m_stats;
    if (s != 0) {
        s->pad8 -= size / page;
        if (s->pad10 < s->pad8)
            s->pad10 = s->pad8;
    }
    return 0;
}
