#include "ux_storage_region.h"

#define STORAGE_IOCTL_FILE_CC "../src/UX/file_system/lv1_storage/storage_ioctl_file.cc"

struct storage_command {
    u64 m_0[2];
    u64 m_command;
    u32 m_18;
    u32 m_in_len;
    u32 m_20;
    u32 m_out_len;
};

class storage_ioctl_file : public region_file {
public:
    storage_ioctl_file(const char *name, storage_device *d) __attribute__((used));
    virtual ~storage_ioctl_file() { }
    virtual int close(bool *destroy);
    virtual int open();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
};

storage_ioctl_file::storage_ioctl_file(const char *name, storage_device *d)
    : region_file(name)
{
    m_device = d;
}

int storage_ioctl_file::close(bool *)
{
    if (m_device->close() != 0)
        return -35;
    return fs_file::close(0);
}

int storage_ioctl_file::open()
{
    switch (m_device->open()) {
    case 0:
        if (m_open_count != 0)
            return -31;
        return fs_file::open();
    case 10:
    case 12:
        return -32;
    case 13:
        return -9;
    default:
        return -35;
    }
}

int storage_ioctl_file::read(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    storage_device *d = m_device;
    u64 len = d->m_unit;
    u64 status = 0;
    int rc = d->wait_for_request_completed(&status, 1);
    if (rc != 0) {
        *done = 0;
        return rc;
    }
    if (len > size)
        len = size;
    m_device->end_turn(0);
    u64 buf = m_device->m_buffer;
    ((u64 *)buf)[2] = status;
    u64 n = 0;
    if (p->copy_user(addr, (char *)buf, len, 1, 1, &n) != 0)
        return -256;
    u64 got = n;
    if (got != len)
        return -256;
    *done = got;
    return rc;
}

int storage_ioctl_file::write(u64 addr, u64 size, u64, u64 *done)
{
    int rc = m_device->wait_for_my_turn();
    switch (rc) {
    case 0:
        break;
    case 2:
        return -13;
    case 13:
        return -9;
    default:
        UX_ERROR(STORAGE_IOCTL_FILE_CC, 179, "unexpected: write() result = %d\n", rc);
        return rc;
    }
    Process *p = current_pthread()->m_process;
    storage_device *d = m_device;
    u64 len = d->m_unit;
    if (len > size)
        len = size;
    storage_command *c = (storage_command *)d->m_buffer;
    u64 n = 0;
    u64 got;
    if (p->copy_user(addr, (char *)c, len, 1, 0, &n) != 0 || (got = n) != len) {
        rc = -256;
        m_device->end_turn(0);
    } else {
        u32 in = c->m_in_len;
        u32 out = c->m_out_len;
        if (got <= 39 || got < in + 40ul || in + 40ul + out > got) {
            rc = -11;
            m_device->end_turn(0);
        } else if (m_device->send_command(c->m_command, 40, in, in + 40ul, out) != 0) {
            rc = -35;
            m_device->end_turn(0);
        } else {
            rc = 0;
            *done = n;
        }
    }
    return rc;
}
