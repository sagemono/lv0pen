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

int sys_accept(int fd, u64 addr, u64 len)
{
    PThread *t = current_pthread();
    Process *p = t->m_process;
    ux_socket *s = reinterpret_cast<ux_socket *>(p->get_file(fd));
    if (s == 0)
        return -1;
    if ((s->m_mode & 2) == 0)
        return -12;
    bool connected = s->is_connected();
    if (connected)
        return -11;
    if (!s->is_listening())
        return -11;
    int n = connected;
    if (len != 0 && p->copy_user(len, (char *)&n, 4, 4, 0, 0) != 0)
        return -256;
    for (;;) {
        if (s->has_pending())
            return s->accept(addr, len);
        select_waiter *w = new (std::nothrow) select_waiter((PThread *)t);
        if (select_waiter_status(w) != 0)
            return -9;
        int r = s->wait(w, 0);
        delete w;
        if (r != 0) {
            if (r != 2)
                UX_ERROR("../src/UX/SystemCalls/accept.cc", 95, "something happens during wait()\n");
            return -13;
        }
    }
}
