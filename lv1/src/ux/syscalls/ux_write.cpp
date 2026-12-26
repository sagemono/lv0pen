#include "ux_fs.h"

long sys_write(int fd, u64 buf, u64 size)
{
    if (buf == 0 || size == 0)
        return 0;
    Process *p = current_pthread()->m_process;
    fs_file *f = (fs_file *)p->get_file(fd);
    if (f == 0)
        return -1;
    if (f->m_mode & 1)
        return -4;
    u64 offset = p->fd_flags(fd);
    u64 done = 0;
    int rc = f->write(buf, size, offset, &done);
    if (rc == -20)
        return -11;
    if (rc != 0)
        return rc;
    if (f->m_mode & 2)
        p->set_fd_flags(fd, 0);
    else
        p->set_fd_flags(fd, offset + done);
    return done;
}
