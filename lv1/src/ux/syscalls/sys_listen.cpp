#include "ux_fs.h"

class ux_socket : public fs_file {
public:
    virtual bool is_bound();
    virtual bool is_connected();
    virtual bool is_listening();
    virtual bool has_pending();
    virtual int bind(u64 addr, u32 len);
    virtual int listen(int backlog);
};

int sys_listen(int fd, int backlog)
{
    Process *p = current_pthread()->m_process;
    ux_socket *s = reinterpret_cast<ux_socket *>(p->get_file(fd));
    if (s == 0)
        return -1;
    if ((s->m_mode & 2) == 0)
        return -12;
    if (s->is_connected())
        return -11;
    if (!s->is_bound())
        return -24;
    if ((unsigned int)(backlog - 1) > 4)
        backlog = 5;
    return s->listen(backlog);
}
