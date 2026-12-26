#include "ux_socket.h"

class socket_pme_msg : public ux_socket {
public:
    socket_pme_msg(const char *name, u64 io_max, socket_pme_msg *peer);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *, u64, u64);
    virtual bool has_pending();
    virtual int bind(u64 addr, int len);
    virtual int accept(u64 addr, u64 lenp);
    virtual int connect(u64 addr, int len);

    char m_398[0x3F8 - 0x398];
};

int sys_socket(int family, int type, int protocol)
{
    int rc = -19;
    if (family == 31) {
        rc = -20;
        if (type == 0) {
            rc = -21;
            if (protocol == 0) {
                socket_pme_msg *s = new (std::nothrow) socket_pme_msg(0, 0, 0);
                if (s == 0)
                    rc = -9;
                else if (fs_node_status(s) != 0)
                    rc = -9;
                else {
                    rc = current_pthread()->m_process->add_file(s);
                    if (rc < 0) {
                        rc = -5;
                        delete s;
                    } else {
                        s->open();
                    }
                }
            }
        }
    }
    return rc;
}
