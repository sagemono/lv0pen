#include "iosys_storage.h"

extern u64 g_iosys_unit_count;
namespace {
struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};
iosys_unit s_iosys_unit;
}

static inline u64 request_address(iosys_mapped_region *r)
{
    return r->m_region->m_base + r->m_offset;
}

iosys_device *storage_vflash::get_bus_device()
{
    return m_target->get_bus_device();
}

u64 storage_vflash::get_type()
{
    storage_manager *m = m_manager;
    if (m->m_flash_ext_a == 1)
        return 14;
    u8 type = m->m_flash_ext_b == 1 ? 0 : 254;
    return type;
}

u64 storage_vflash::get_hosttype()
{
    return m_target->get_type();
}

int storage_vflash::v44()
{
    return 0;
}

storage_device *storage_vflash::get_target()
{
    return m_target;
}

u64 storage_vflash::send_device_command(u64 lpar, u64 cmd, u64 cmd_addr, u64 cmd_size,
                                         u64 data_addr, u64 data_size, u64 *tag, u64 flags)
{
    u64 type = m_target->get_type();
    if (cmd != 49 || type != 0) {
        if ((cmd != 49 && cmd != 164 && cmd != 167) || type != 14)
            return -17;
    }
    return m_target->send_device_command(lpar, cmd, cmd_addr, cmd_size, data_addr, data_size,
                                         tag, flags | 1UL << 32);
}

long storage_vflash::get_async_status(u64 lpar, u64 *tag, u64 *status, u64)
{
    return m_target->get_async_status(lpar, tag, status, 1);
}

long storage_vflash::check_async_status(u64 lpar, u64 tag, u64 *status, u64)
{
    return m_target->check_async_status(lpar, tag, status, 1);
}

void storage_vflash::raise_outlet(io_irq_outlet *o, u8)
{
    m_target->raise_outlet(o, 1);
}

storage_vflash::~storage_vflash()
{
}

int storage_vflash::unmap_dma(iosys_mapped_region *a)
{
    int rc = m_target->unmap_dma_locked(a);
    if (rc != 0)
        return rc;
    m_dma.erase(a);
    return 0;
}

int storage_vflash::release_dma(iosys_reserved_region *a)
{
    int rc = m_target->release_dma_locked(a);
    if (rc != 0)
        return rc;
    m_segments.erase(a);
    return 0;
}

int storage_vflash::map_dma(iosys_reserved_region *a, u64 b, u64 c, u64 *d, iosys_mapped_region **e, u64 f, u64 g)
{
    int rc = m_target->map_dma_locked(a, b, c, d, e, f, g);
    if (rc != 0)
        return rc;
    m_dma.insert(*(u64 *)e, g);
    return 0;
}

int storage_vflash::reserve_dma(u64 a, iosys_reserved_region **b, u64 c, u64 d)
{
    int rc = m_target->reserve_dma_locked(a, b, c, d);
    if (rc != 0)
        return rc;
    m_segments.insert(*(u64 *)b, d);
    return 0;
}

long storage_vflash::v40(u64 lpar, u64, u64 start, u64 count, u64 flags, u64 addr, u64 *tag)
{
    if (m_plain_table)
        flags &= ~4UL;
    if (get_type() == 0 && m_target->get_type() == 14)
        flags |= 4;
    return m_target->read(lpar, m_region, start, count, flags | 0x100000000UL, addr, tag);
}

long storage_vflash::v43()
{
    set_blk_size(m_target->m_blk_size);
    u64 region = m_region;
    storage_regions *rs = m_target->m_regions;
    storage_region_slot *r = 0;
    storage_list_node<storage_region_slot> *n;
    if (region != 0) {
        if (rs->m_version == 0)
            goto done;
        n = rs->m_list.m_head;
        u64 i = 0;
        while (i++ < region) {
            n = n->m_next;
            if (n == 0)
                goto done;
        }
    } else {
        n = rs->m_list.m_head;
    }
    r = n->m_object;
done:
    set_n_blocks(r->m_size);
    start();
    return 0;
}

u64 storage_vflash::get_port()
{
    return m_manager->m_flash_ext_b == 1 ? 2 : 0;
}

static u64 s_vflash[sizeof(storage_vflash) / sizeof(u64)];

void storage_device::create_vflash()
{
    storage_manager *m = m_manager;
    bool on = m->m_flash_ext_a == 1;
    if (!on)
        on = m->m_flash_ext_b == 1;
    if (on) {
        u64 id;
        {
            spin_lock::guard g(&m->m_devices_lock);
            id = ++*(volatile s64 *)&m->m_vflash_id;
        }
        storage_vflash *vf = new (s_vflash) storage_vflash(m, id, this);
        set_redirect(vf);
        vf->connect_irq(m_irq);
    }
}

int storage_vflash::unmap_dma_at(u64 a, u64 b, iosys_mapped_region *req)
{
    char out[16];
    int rc = m_target->unmap_dma_range(a, b, req->m_size, (u32 *)out);
    if (rc != 0)
        return rc;
    m_dma.erase((u64)req);
    return 0;
}

int storage_vflash::map_dma_at(iosys_reserved_region *a, u64 b, u64 c, u64 d, iosys_mapped_region **e, u64 f, u64 g)
{
    u32 out[4];
    int rc = m_target->map_dma_at_locked(g, b, d, c, f, out);
    if (rc != 0)
        return rc;
    u64 r = m_target->find_mapped_locked(b);
    *(u64 *)e = r;
    rc = m_dma.insert(r, g);
    if (rc != 0) {
        m_target->unmap_dma_range(g, b, c, out);
        return rc;
    }
    return 0;
}

int storage_vflash::confirm_close(u64 lpar)
{
    char out[16];
    int rc = confirm_close_common(lpar);
    if (rc != 0)
        return rc;
    storage_pair *p = m_dma.first_used();
    while (p != 0) {
        iosys_mapped_region *r = (iosys_mapped_region *)p->key;
        u64 owner = p->value;
        p->key = 0;
        if (owner == lpar) {
            if (lpar != 0)
                m_target->unmap_dma_range(lpar, request_address(r), r->m_size, (u32 *)out);
            else
                m_target->unmap_dma_locked((u64)r);
        }
        p = m_dma.first_used();
    }
    p = m_segments.first_used();
    while (p != 0) {
        u64 seg = p->key;
        u64 owner = p->value;
        p->key = 0;
        if (lpar == owner)
            m_target->release_dma_locked(seg);
        p = m_segments.first_used();
    }
    return rc;
}

long storage_vflash::v41(u64 lpar, u64, u64 start, u64 count, u64 flags, u64 addr, u64 *tag)
{
    if (m_plain_table)
        flags &= ~4UL;
    if (get_type() == 0 && m_target->get_type() == 14)
        flags |= 4;
    return m_target->write(lpar, m_region, start, count, flags | 0x100000000UL, addr, tag);
}
