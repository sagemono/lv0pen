#include "ux_fs.h"

int sys_close(int fd)
{
    Process *p = current_pthread()->m_process;
    fs_file *f = reinterpret_cast<fs_file *>(p->get_file(fd));
    if (f == 0)
        return -1;
    p->free_fd(fd);
    bool destroy = false;
    f->close(&destroy);
    if (destroy)
        delete f;
    return 0;
}
