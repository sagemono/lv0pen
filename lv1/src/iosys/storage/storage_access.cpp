#include "iosys_storage.h"

u64 check_access(u64 lpar, u64 type, u64 key, u64 permissions);

u64 storage_write(u64 lpar, u64 dev, u64 region, u64 start, u64 count, u64 flags,
                  u64 lpar_addr, u64 *tag)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    return d->write(lpar, region, start, count, flags, lpar_addr, tag);
}

u64 storage_read(u64 lpar, u64 dev, u64 region, u64 start, u64 count, u64 flags,
                 u64 lpar_addr, u64 *tag)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    return d->read(lpar, region, start, count, flags, lpar_addr, tag);
}

u64 storage_get_region_acl(u64 lpar, u64 dev, u64 region, u64 index, u64 *laid,
                           u64 *rights)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    if (check_access(lpar, 4, 1, 1) != 0)
        return -4;
    int rc = d->get_region_acl(lpar, region, index, laid, rights);
    return rc;
}

u64 storage_set_region_acl(u64 lpar, u64 dev, u64 region, u64 laid, u64 rights,
                           u64 *out)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    if (check_access(lpar, 4, 1, 1) != 0)
        return -4;
    int rc = d->set_region_acl(lpar, region, laid, rights, out);
    return rc;
}

u64 storage_delete_region(u64 lpar, u64 dev, u64 region, u64 *tag)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    if (check_access(lpar, 4, 1, 1) != 0)
        return -4;
    int rc = d->delete_region(lpar, region, tag);
    return rc;
}

u64 storage_create_region(u64 lpar, u64 dev, u64 start, u64 count, u64 unknown, u64 laid,
                          u64 *region, u64 *tag)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    if (check_access(lpar, 4, 1, 1) != 0)
        return -4;
    return d->create_region(lpar, start, count, unknown, laid, region, tag);
}

u64 storage_send_device_command(u64 lpar, u64 dev, u64 cmd, u64 cmd_addr, u64 cmd_size,
                                u64 data_addr, u64 data_size, u64 *tag)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    return d->send_device_command(lpar, cmd, cmd_addr, cmd_size, data_addr, data_size, tag, 0);
}

u64 storage_check_async_status(u64 lpar, u64 dev, u64 tag, u64 *status)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    return d->check_async_status(lpar, tag, status, 0);
}

u64 storage_get_async_status(u64 lpar, u64 dev, u64 *tag, u64 *status)
{
    storage_device *d = g_storage_manager->get_device(dev);
    if (d == 0)
        return -6;
    if (!(unsigned char)d->is_owner(lpar))
        return -11;
    return d->get_async_status(lpar, tag, status, 0);
}
