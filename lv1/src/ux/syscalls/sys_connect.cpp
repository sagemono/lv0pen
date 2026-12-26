#include "ux_fs.h"

class ux_socket : public fs_file {
public:
    virtual bool is_bound();
    virtual bool is_connected();
    virtual bool is_listening();
    virtual bool has_pending();
    virtual int bind(u64 addr, u32 len);
    virtual int listen(int backlog);
    virtual int accept(u64 addr, u64 len);
    virtual int connect(u64 addr, u32 len);
};

void select_waiter_abandon(select_waiter *w);

int sys_connect(int fd, u64 addr, u32 len)
{
    PThread *t = current_pthread();
    ux_socket *s = reinterpret_cast<ux_socket *>(t->m_process->get_file(fd));
    if (s == 0)
        return -1;
    if ((s->m_mode & 2) == 0)
        return -12;
    if (s->is_connected())
        return -26;
    select_waiter *w = new (std::nothrow) select_waiter((PThread *)t);
    if (select_waiter_status(w) != 0)
        return -9;
    int r = s->connect(addr, len);
    if (r == 0) {
        r = s->wait(w, 0);
        switch (r) {
        case 2:
            select_waiter_abandon(w);
            return -13;
        }
    }
    delete w;
    return r;
}
