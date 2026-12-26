#define FS_FILE_CONTROL_ARGS
#define STORAGE_REGION_FILE_UNIT
#include "ux_storage_region.h"

#define STORAGE_REGION_FILE_CC "../src/UX/file_system/lv1_storage/storage_region_file.cc"

void region_file::pread(void *, u64, u64)
{
}

bool region_file::can_control(u64)
{
    return false;
}

region_file::~region_file()
{
}

region_file::region_file(const char *name)
    : storage_file(name, 0)
{
}

class storage_region_file : public region_file {
public:
    storage_region_file(const char *name, storage_region *r, u64 flags) __attribute__((used));
    virtual ~storage_region_file() { }
    virtual bool can_control(u64 cmd);
    virtual int close(bool *destroy);
    virtual int open();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);

    int write_flags(u64 addr, u64 size, u64 offset, u64 *done, u64 flags);
};

bool storage_region_file::can_control(u64 cmd)
{
    return (int)cmd <= 4;
}

int storage_region_file::close(bool *)
{
    if (m_region->close() != 0)
        return -35;
    return fs_file::close(0);
}

int storage_region_file::open()
{
    switch (m_region->open()) {
    case 0:
        m_io_max = m_region->m_device->m_block_size * m_region->m_sectors;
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

int storage_region_file::read(u64 addr, u64 size, u64 offset, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 fsize = m_io_max;
    if (fsize <= offset) {
        *done = 0;
        return 0;
    }
    if (offset + size > fsize)
        size = fsize - offset;
    u64 n = 0;
    u64 total = 0;
    u64 got = 0;
    if (__builtin_expect(size != 0, 1)) {
        do {
            u64 len = size - total;
            n = 0;
            int rc = m_region->read(offset, len, addr, m_flags, &n, p);
            offset += len;
            addr += len;
            switch (rc) {
            case 0:
                break;
            case 9:
                return -35;
            case 2:
                return -13;
            case 13:
                return -9;
            default:
                UX_ERROR(STORAGE_REGION_FILE_CC, 137,
                         "unexpected: read_region() region_result = %d\n", rc);
                return rc;
            }
            if (__builtin_expect(len != n, 0)) {
                got = total + n;
                break;
            }
            total += len;
            got = total;
        } while (__builtin_expect(size > total, 1));
    }
    *done = got;
    return 0;
}

int storage_region_file::write_flags(u64 addr, u64 size, u64 offset, u64 *done, u64 flags)
{
    if (__builtin_expect(m_region->m_device->m_type == 14, 1) && (flags & 0xDFFFFFFFul) != 0)
        return 9;
    Process *p = current_pthread()->m_process;
    u64 fsize = m_io_max;
    if (fsize <= offset)
        return -36;
    if (offset + size > fsize)
        size = fsize - offset;
    u64 n = 0;
    u64 total = 0;
    u64 got = 0;
    if (__builtin_expect(size != 0, 1)) {
        do {
            u64 len = size - total;
            n = 0;
            int rc = m_region->write(offset, len, addr, flags | m_flags, &n, p);
            offset += len;
            addr += len;
            switch (rc) {
            case 0:
                break;
            case 9:
                return -35;
            case 2:
                return -13;
            case 13:
                return -9;
            default:
                UX_ERROR(STORAGE_REGION_FILE_CC, 232,
                         "unexpected: write_region() region_result = %d\n", rc);
                return rc;
            }
            if (__builtin_expect(len != n, 0)) {
                got = total + n;
                break;
            }
            total += len;
            got = total;
        } while (__builtin_expect(size > total, 1));
    }
    *done = got;
    return 0;
}

int storage_region_control_2(storage_region_file *f, u64 cmd, u64 offset, u64 size, u64 uarg)
{
    u64 count = 0;
    Process *p = current_pthread()->m_process;
    int rc = -256;
    if (__builtin_expect(cmd == 2, 0)) {
        if (p->copy_user(uarg, (char *)&count, 8, 8, 0, 0) == 0) {
            rc = f->write_flags(0, size, offset, &count, 0x80000000ul);
            if (rc == 0)
                p->copy_user(uarg, (char *)&count, 8, 8, 1, 0);
        }
    } else
        rc = f->write_flags(0, size, offset, &count, 0x80000000ul);
    return rc;
}

int storage_region_file::write(u64 addr, u64 size, u64 offset, u64 *done)
{
    return write_flags(addr, size, offset, done, 0);
}

int storage_region_control_4(storage_region_file *f, u64 cmd, u64 offset, u64 size, u64 addr, u64 uarg)
{
    u64 count = 0;
    Process *p = current_pthread()->m_process;
    int rc = -256;
    if (__builtin_expect(cmd == 4, 0)) {
        if (p->copy_user(uarg, (char *)&count, 8, 8, 0, 0) == 0) {
            rc = f->write_flags(addr, size, offset, &count, 0x20000000);
            if (rc == 0)
                p->copy_user(uarg, (char *)&count, 8, 8, 1, 0);
        }
    } else
        rc = f->write_flags(addr, size, offset, &count, 0x20000000);
    return rc;
}

int storage_region_control_3(storage_region_file *f, u64 cmd, u64 offset, u64 size, u64 addr, u64 uarg)
{
    u64 count = 0;
    Process *p = current_pthread()->m_process;
    int rc = -256;
    if (__builtin_expect(cmd == 3, 0)) {
        if (p->copy_user(uarg, (char *)&count, 8, 8, 0, 0) == 0) {
            rc = f->write_flags(addr, size, offset, &count, 0x40000000);
            if (rc == 0)
                p->copy_user(uarg, (char *)&count, 8, 8, 1, 0);
        }
    } else
        rc = f->write_flags(addr, size, offset, &count, 0x40000000);
    return rc;
}

storage_region_file::storage_region_file(const char *name, storage_region *r, u64 flags)
    : region_file(name)
{
    m_control[0] = (storage_control_fn)storage_region_control_2;
    m_control[1] = (storage_control_fn)storage_region_control_3;
    m_control[2] = (storage_control_fn)storage_region_control_2;
    m_control[3] = (storage_control_fn)storage_region_control_3;
    m_region = r;
    m_flags = flags;
    m_control[4] = (storage_control_fn)storage_region_control_4;
}
