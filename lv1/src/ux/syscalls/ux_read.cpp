#include "ux_fs.h"

long sys_read(int fd, u64 buf, u64 size)
{
    if (buf == 0 || size == 0)
        return 0;
    if (buf - 0x80000000UL <= 0xFFFFFFF)
        return -256;
    Process *p = current_pthread()->m_process;
    fs_file *f = (fs_file *)p->get_file(fd);
    if (f == 0)
        return -1;
    if (f->m_mode & 1)
        return -4;
    u64 offset = p->fd_flags(fd);
    u64 done = 0;
    int rc = f->read(buf, size, offset, &done);
    switch (rc) {
    case 0:
        break;
    case 2:
        return -13;
    case -20:
        return -11;
    default:
        return rc;
    }
    if (f->m_mode & 2)
        p->set_fd_flags(fd, 0);
    else
        p->set_fd_flags(fd, offset + done);
    return done;
}
