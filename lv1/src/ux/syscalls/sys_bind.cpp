#include "ux_fs.h"

class ux_socket : public fs_file {
public:
    virtual bool is_bound();
    virtual bool is_connected();
    virtual bool is_listening();
    virtual bool has_pending();
    virtual int bind(u64 addr, u32 len);
};

int sys_bind(int fd, u64 addr, u32 len)
{
    Process *p = current_pthread()->m_process;
    ux_socket *s = reinterpret_cast<ux_socket *>(p->get_file(fd));
    if (s == 0)
        return -1;
    if ((s->m_mode & 2) == 0)
        return -12;
    if (s->is_connected())
        return -26;
    if (s->is_bound())
        return -11;
    return s->bind(addr, len);
}
