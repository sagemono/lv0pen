#include "ux_ramdisk.h"

ramdisk_dir::ramdisk_dir(const char *name, u64 io_max)
    : fs_dir(name, io_max, 1537)
{
}

ramdisk_dir::~ramdisk_dir()
{
}

int ramdisk_dir::get_type()
{
    switch (release_ramdisk()) {
    case 0:
        break;
    case -16:
        return 14;
    default:
        return -65535;
    }
    fs_dir *parent = m_parent;
    parent->m_parent->remove(parent);
    return 1;
}

int ramdisk_file::write(u64, u64, u64, u64 *)
{
    return -20;
}

void ramdisk_file::pread(void *buf, u64 offset, u64 size)
{
    memcpy_stub(buf, data() + offset, size);
}

int ramdisk_file::read(u64 addr, u64 size, u64 offset, u64 *done)
{
    Process *p = current_pthread()->m_process;
    if (offset >= m_io_max) {
        *done = 0;
        return 0;
    }
    if (offset + size > m_io_max)
        size = m_io_max - offset;
    u64 n = 0;
    int rc = p->copy_user(addr, data() + offset, size, 1, 1, &n);
    if (rc == 0) {
        *done = size;
        return rc;
    }
    *done = 0;
    long result = rc;
    if (rc == -5)
        result = -256;
    return result;
}

ramdisk_file::ramdisk_file(const char *name, u64 io_max, int *owner)
    : fs_file(name, io_max, owner, 1536)
{
}

ramdisk_file::~ramdisk_file()
{
}
