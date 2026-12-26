#include "ux_fs.h"

class event_queue {
public:
    int receive(void *buf, u64 size);
    void send(int type, u8 size, u64 w0, u64 w1, u64 w2, u64 w3);

    u8 m_head[0x28];
    u64 m_event_size;
};
extern event_queue *g_event_queue;

static inline int receive_event(void *buf, u64 size)
{
    event_queue *q = g_event_queue;
    if (__builtin_expect(q != 0, 0))
        return q->receive(buf, size);
    return -1;
}

static inline void send_event(int type, u8 size, u64 w0, u64 w1, u64 w2, u64 w3)
{
    event_queue *q = g_event_queue;
    if (__builtin_expect(q != 0, 0))
        q->send(type, size, w0, w1, w2, w3);
}

class sm_event_file : public fs_file {
public:
    sm_event_file(const char *name) __attribute__((used));
    virtual ~sm_event_file();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);
};

sm_event_file::sm_event_file(const char *name)
    : fs_file(name, __builtin_expect(g_event_queue != 0, 1) ? g_event_queue->m_event_size : 0, 0, 0)
{
}

void sm_event_file::pread(void *, u64, u64)
{
}

sm_event_file::~sm_event_file()
{
}

int sm_event_file::read(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    if (size > 40)
        size = 40;
    u64 n = 0;
    char buf[40];
    if (p->copy_user(addr, buf, size, 1, 0, &n) != 0)
        return -256;
    event_queue *q = g_event_queue;
    int rc = -35;
    if (__builtin_expect(q != 0, 0))
        rc = q->receive(buf, 40);
    switch (rc) {
    case 0:
        break;
    case -6:
        return -2;
    default:
        return -35;
    }
    if (p->copy_user(addr, buf, size, 1, 1, &n) != 0)
        return -256;
    *done = n;
    return 0;
}

int sm_event_file::write(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 n = 0;
    u64 buf[4];
    if (size > 32)
        size = 32;
    if (p->copy_user(addr, (char *)buf, size, 1, 0, &n) != 0)
        return -256;
    send_event(160, n, buf[0], buf[1], buf[2], buf[3]);
    *done = n;
    return 0;
}
