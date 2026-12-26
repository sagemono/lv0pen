#include "ux_fs.h"

enum { SEEK_SET = 0, SEEK_CUR = 1, SEEK_END = 2 };

long sys_lseek(int fd, long offset, int whence)
{
    Process *p = current_pthread()->m_process;
    fs_node *f = reinterpret_cast<fs_node *>(p->get_file(fd));
    if (f == 0)
        return -1;
    if ((f->m_mode & 2) != 0)
        return -10;
    long pos = p->fd_flags(fd);
    switch (whence) {
    case SEEK_SET:
        pos = offset;
        break;
    case SEEK_CUR:
        pos += offset;
        break;
    case SEEK_END:
        pos = offset + f->m_io_max;
        break;
    default:
        return -11;
    }
    if (pos < 0)
        return -11;
    p->set_fd_flags(fd, pos);
    return pos;
}
