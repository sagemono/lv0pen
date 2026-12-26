#include "ux_storage_region.h"

#define STORAGE_REGION_FILE "../src/UX/Kernel/storage_region.cc"

int storage_region::close()
{
    int rc = 0;
    u64 n = m_open_count - 1;
    m_open_count = n;
    if (n == 0) {
        rc = m_device->close();
        m_access = n;
        m_sectors = -1;
    }
    return rc;
}

int storage_region::open()
{
    if (!ready()) {
        int rc = m_device->open();
        if (__builtin_expect(rc != 0, 0))
            return rc;
        if (m_region_id == 0) {
            m_sectors = m_device->m_blocks;
        } else {
            if (!m_device->get_region(m_region_id, &m_sectors, &m_access))
                return 10;
            if (m_region_id == 5)
                m_access = 0;
        }
    }
    m_open_count++;
    return 0;
}

storage_region::storage_region(storage_device *d, u64 region_id)
{
    m_open_count = 0;
    m_device = d;
    m_region_id = region_id;
    m_sectors = -1;
    m_access = 0;
}

storage_region::~storage_region()
{
}

int storage_region::read(u64 offset, u64 size, u64 buf, u64 flags, u64 *done, Process *p)
{
    int rc = m_device->wait_for_my_turn();
    if (rc != 0)
        return rc;
    storage_device *d = m_device;
    u64 n = 0;
    flags |= m_access;
    u64 total = 0;
    u64 unit = d->m_unit;
    if (size != 0) {
        for (;;) {
            u64 base = -d->m_block_size & offset;
            u64 end = unit + base;
            u64 len = end - offset;
            if (len > size - total) {
                len = size - total;
                end = len + offset;
            }
            int r = d->start_read(m_region_id, offset, end, flags);
            if (r != 0)
                return r;
            u64 status = 0;
            r = m_device->wait_for_request_completed(&status, 0);
            if (r != 0 || status != 0) {
                if (status != 0) {
                    UX_ERROR(STORAGE_REGION_FILE, 182, "device_status = %x\n", status);
                    return 9;
                }
                return r;
            }
            n = 0;
            if (p == 0) {
                total += len;
                u64 src = offset - base + m_device->m_buffer;
                offset = end;
                memcpy_stub((void *)buf, (void *)src, len);
                buf += len;
                n = len;
                if (size <= total)
                    break;
            } else {
                r = p->copy_user(buf, (char *)(offset - base + m_device->m_buffer),
                                 len, 1, 1, &n);
                if (r != 0) {
                    if (total == 0) {
                        *done = 0;
                        m_device->end_turn(0);
                        return r;
                    }
                    break;
                }
                total += n;
                if (len != n)
                    break;
                buf += len;
                offset = end;
                if (size <= total)
                    break;
            }
            d = m_device;
        }
    }
    *done = total;
    m_device->end_turn(0);
    return rc;
}

int storage_region::write(u64 offset, u64 size, u64 buf, u64 flags, u64 *done, Process *p)
{
    int rc = m_device->wait_for_my_turn();
    if (rc != 0)
        return rc;
    storage_device *d = m_device;
    u64 n = 0;
    flags |= m_access;
    u64 total = 0;
    u64 unit = d->m_unit;
    if (size != 0) {
        u64 mask = -unit;
        for (;;) {
            u64 base = mask & offset;
            u64 len = unit + base - offset;
            if (len > size - total)
                len = size - total;
            if (unit != len) {
                int r = d->start_read(m_region_id, base, unit + base, flags);
                if (r != 0)
                    return r;
                u64 status = 0;
                r = m_device->wait_for_request_completed(&status, 0);
                if (r != 0 || status != 0) {
                    if (status != 0) {
                        UX_ERROR(STORAGE_REGION_FILE, 298, "device_status = %x\n", status);
                        return 9;
                    }
                    return r;
                }
                d = m_device;
            }
            n = 0;
            if (buf != 0) {
                if (p != 0) {
                    int r = p->copy_user(buf, (char *)(offset - base + d->m_buffer),
                                         len, 1, 0, &n);
                    if (r != 0) {
                        if (total == 0) {
                            *done = 0;
                            m_device->end_turn(0);
                            return r;
                        }
                        break;
                    }
                    d = m_device;
                } else {
                    memcpy_stub((void *)(offset - base + d->m_buffer), (void *)buf, len);
                    d = m_device;
                    n = len;
                }
            } else {
                n = len;
            }
            int r = d->start_write(m_region_id, base, unit + base, flags);
            if (r != 0)
                return r;
            u64 status = 0;
            r = m_device->wait_for_request_completed(&status, 0);
            if (r != 0 || status != 0) {
                if (status != 0) {
                    UX_ERROR(STORAGE_REGION_FILE, 351, "device_status = %x\n", status);
                    return 9;
                }
                return r;
            }
            total += n;
            if (buf != 0)
                buf += n;
            if (n != len)
                break;
            offset = unit + base;
            if (size <= total)
                break;
            d = m_device;
        }
    }
    *done = total;
    m_device->end_turn(0);
    return rc;
}
