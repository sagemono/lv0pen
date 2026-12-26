#define CONSOLE_DEVICE_IMPL
#include "console_devices.h"

class log_buffer {
public:
    void init(u64 size, char *buf);
    ~log_buffer();
    int write(const void *src, u64 n, u64 *done);
    int read(void *dst, u64 n, u64 *done);
    char pad[56];
};

void buffer_device::v9()
{
}

int buffer_device::receive(void *buf, u64 size, u16 *len)
{
    *len = 0;
    return 0;
}

int buffer_device::init()
{
    return 0;
}

int buffer_device::v5()
{
    return 0;
}

int buffer_device::v6()
{
    return 0;
}

int buffer_device::v7()
{
    return 0;
}

int buffer_device::poll(void *buf, u64 size, u16 *len)
{
    u64 n = 0;
    m_log->read(buf, size, &n);
    *len = n;
    return 0;
}

int buffer_device::send(const void *buf, u64 len, u16 *status)
{
    *status = 16;
    u16 left = len - 16;
    rw_spin_lock::writer_lock w(&m_lock);
    const char *p = (const char *)buf + 16;
    while (left != 0) {
        u64 n = 0;
        if (m_log->write(p, left, &n) != 0) {
            *status += n;
            return -2;
        }
        left -= n;
        p += n;
        *status += n;
    }
    return 0;
}

buffer_device::~buffer_device()
{
    delete m_log;
}

buffer_device::buffer_device(console_port *p, u64 size, char *buf) : console_device(p)
{
    m_log = 0;
    log_buffer *l = new (std::nothrow) log_buffer;
    if (l != 0)
        l->init(size, buf);
    m_log = l;
}
