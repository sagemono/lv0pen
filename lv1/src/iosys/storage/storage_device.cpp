#define STORAGE_DEVICE_UNIT
#define STORAGE_LIST_NEXT_OBJECT
#include "iosys_storage.h"
#include "console.h"
#include "cellos_std.h"
#include "memory_region.h"
#include "event_port.h"
#include "ppe_tracer.h"
#include "io_irq.h"

u64 get_lpar_auth_id(u64 lpar, u64 *auth_id);
class device_irq_callback : public irq_callback {
public:
    storage_device *m_object;
    void (storage_device::*m_method)(io_irq_outlet *);

    device_irq_callback(storage_device *d, void (storage_device::*m)(io_irq_outlet *))
        : m_object(d), m_method(m) { }
    void invoke(void *source, bool *)
    {
        (m_object->*m_method)((io_irq_outlet *)source);
    }
};

static inline u64 swap_zero(u64 *p)
{
    u64 old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tstdcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(p), "r"(0UL) : "cr0", "memory");
    return old;
}

int storage_device::map_mmio(u64, u64)
{
    return -20;
}

int storage_device::map_mmio_region(u64, u64, u64, u64 *)
{
    return -20;
}

int storage_device::unmap_mmio_region(u64, u64)
{
    return -20;
}

int storage_device::unmap_mmio(u64)
{
    return -20;
}

int storage_device::unmap_io(u64 a, u64 b, u64 c, u64 d, bool e)
{
    iosys_device *bus = get_bus_device();
    int rc = -26;
    if (bus != 0)
        rc = bus->unmap_io(a, b, c, d, e);
    return rc;
}

int storage_device::release_io(u64 a)
{
    iosys_device *bus = get_bus_device();
    int rc = -26;
    if (bus != 0)
        rc = bus->release_io(a);
    return rc;
}

int storage_device::translate(u64 a, u64 *b)
{
    iosys_device *bus = get_bus_device();
    int rc = -26;
    if (bus != 0)
        rc = bus->translate(a, b);
    return rc;
}

u64 storage_device::get_hosttype()
{
    return get_type();
}

u64 storage_device::get_port()
{
    return 0;
}

bool storage_device::has_regions()
{
    return true;
}

int storage_device::abort_request(u64)
{
    return 0;
}

int storage_device::confirm_request(u64)
{
    return 0;
}

long storage_device::start_rw(u64, u64, u32, u64, u32, u64 *)
{
    return -26;
}

long storage_device::start_command(u64, u32, u64, u32, u64, u32, u64 *)
{
    return -26;
}

storage_device *storage_device::v50()
{
    return 0;
}

void storage_device::v27()
{
}

void storage_device::on_interrupt(io_irq_outlet *o)
{
    raise_outlet(o, 0);
}

void storage_device::set_blk_size(u64 n)
{
    if (m_blk_size != n)
        m_blk_size = n;
}

void storage_device::set_n_blocks(u64 n)
{
    if (m_n_blocks != n)
        m_n_blocks = n;
}

u64 storage_device::get_meddling()
{
    return 0;
}

iosys_mapped_region *storage_device::find_mapped(u64 a)
{
    iosys_device *bus = get_bus_device();
    if (bus != 0)
        bus->find_mapped_locked(a);
}

iosys_reserved_region *storage_device::find_dma(u64 a)
{
    iosys_device *bus = get_bus_device();
    if (bus != 0)
        bus->find_dma_locked(a);
}

int storage_device::release_dma(iosys_reserved_region *a)
{
    iosys_device *bus = get_bus_device();
    if (bus != 0)
        return bus->release_dma_locked(a);
    return -26;
}

int storage_device::unmap_dma_at(u64 a, u64 b, iosys_mapped_region *r)
{
    iosys_device *bus = get_bus_device();
    char out[16];
    if (bus != 0)
        return bus->unmap_dma_range(a, b, r->m_size, (u32 *)out);
    return -26;
}

int storage_device::unmap_dma(iosys_mapped_region *a)
{
    iosys_device *bus = get_bus_device();
    if (bus != 0)
        return bus->unmap_dma_locked(a);
    return -26;
}

int storage_device::map_dma(iosys_reserved_region *a, u64 b, u64 c, u64 *d, iosys_mapped_region **e, u64 f, u64 g)
{
    iosys_device *bus = get_bus_device();
    if (bus != 0)
        return bus->map_dma_locked(a, b, c, d, e, f, g);
    return -26;
}

int storage_device::reserve_dma(u64 a, iosys_reserved_region **b, u64 c, u64 d)
{
    iosys_device *bus = get_bus_device();
    if (bus != 0)
        return bus->reserve_dma_locked(a, b, c, d);
    return -26;
}

static inline int storage_bus_allocate_io(iosys_device *bus, u64 size, u64 *base, u64 shift)
{
    typedef int (*slot_fn)(iosys_device *, u64, u64 *, u64);
    return ((slot_fn)(*(void ***)bus)[11])(bus, size, base, shift);
}

int storage_device::allocate_io(u64 a, u64 *b, u64 c, u64 d)
{
    int rc = -26;
    iosys_device *bus = get_bus_device();
    if (bus != 0) {
        rc = storage_bus_allocate_io(bus, a, b, c);
        if (rc != 0)
            bus->print();
    }
    return rc;
}

void storage_device::raise_outlet(io_irq_outlet *o, u8 kind)
{
    u64 id = o->m_lpar->m_entry.m_id;
    if (m_busy == 0)
        return;
    for (int i = 0; i < 16; i++) {
        bool mine = m_requests[i].m_valid && m_requests[i].m_lpar == id;
        bool hit = mine;
        if (hit && m_requests[i].m_kind == kind) {
            io_irq_outlet_raise(o);
            return;
        }
    }
}

long storage_device::get_region_acl(u64 lpar, u64 region, u64 index, u64 *laid, u64 *rights)
{
    if (!has_regions())
        return -16;
    return m_regions->get_acl(lpar, region, index, laid, rights);
}

long storage_device::alloc_request(u64 *slot, u64 lpar, u64 addr, u64 size, u64 flags)
{
    u64 busy = m_busy;
    if (busy == 0xFFFF)
        return -9;
    memory_segment *seg = 0;
    if (size != 0 && lpar != 0 && (flags & 0x80000000) == 0) {
        if (!get_bus_device()->has_ea(addr)) {
            seg = (memory_segment *)segments_of((::lpar *)t_partition)->get_containing(addr, false);
            if (seg == 0)
                return -6;
            if (seg->m_class_name != g_memory_segment_kind)
                return -8;
            if (seg->m_size - (addr - seg->m_key) < size)
                return -6;
            seg->add_user();
        }
        busy = m_busy;
    }
    u64 bit = (busy + 1) & ~busy;
    long i = 63 - (int)cntlzd(bit);
    m_busy = busy | bit;
    *slot = i;
    m_requests[i].m_lpar = lpar;
    m_requests[*slot].m_size = size;
    m_requests[*slot].m_segment = seg;
    m_requests[*slot].m_region = 0;
    if ((flags & (1UL << 32)) == 0) {
        m_requests[*slot].m_kind = 0;
        return 0;
    }
    u64 n = *slot;
    *slot = n | 1UL << 63;
    m_requests[n].m_kind = 1;
    return 0;
}

long storage_device::translate_ea(u64 addr, u64 id, u64 *real, u64 *size, u64 *offset)
{
    long rc = -11;
    if (g_partition_table->last_id() >= id && !g_partition_table->is_available(id)) {
        lpar *p = (lpar *)g_partition_table->at(id);
        if (p != 0) {
            segment_map *m = segments_of(p);
            if (m != 0) {
                memory_segment *seg = (memory_segment *)m->get_containing(addr, false);
                if (seg != 0) {
                    u64 off = addr - seg->m_key;
                    *offset = off;
                    rc = -3;
                    if (seg->m_class_name == g_memory_segment_kind) {
                        page_store *pg = seg->m_store;
                        rc = -2;
                        if (pg != 0) {
                            *real = pg->real(off);
                            *size = seg->m_size;
                            rc = 0;
                        }
                    }
                }
            }
        }
    }
    return rc;
}

int storage_device::connect_irq(u64 irq)
{
    m_irq = irq;
    m_irq_handle = get_bus_device()->find_mapped_ea(m_irq);
    return 0;
}

long storage_device::activate()
{
    m_state = 1;
    long rc = v43();
    if (rc == 0)
        m_manager->add_listener(this);
    return rc;
}

int storage_device::map_io(u64 a, u64 b, u64 c, u64 d, u64 *e)
{
    iosys_device *bus = get_bus_device();
    int rc = -26;
    if (bus != 0)
        rc = bus->map_io(a, b, c, d, e);
    return rc;
}

int storage_device::close(u64 lpar)
{
    long rc = -11;
    if (__builtin_expect((unsigned char)is_owner(lpar), 0) && cancel_request(lpar) == 0 && confirm_close(lpar) == 0)
        rc = 0;
    return rc;
}

storage_device::~storage_device()
{
}

long storage_device::set_region_acl(u64 lpar, u64 region, u64 laid, u64 rights, u64 *out)
{
    if (!has_regions())
        return -16;
    int state = m_state;
    m_state = 5;
    long rc = m_regions->set_acl(lpar, region, laid, rights, out);
    if (rc != 0) {
        m_state = state;
        return rc;
    }
    storage_manager *m = m_manager;
    m_acl_lpar = lpar;
    m_acl_region = *out;
    if ((m->m_flash_ext_a == 1 || m->m_flash_ext_b == 1) && (rights & 8) != 0)
        m_requests[*out].m_region = region;
    else
        m_requests[*out].m_region = 0;
    return rc;
}

storage_device::storage_device(storage_manager *m, u64 a)
    : iosys_device(a), m_manager(m), m_regions(0), m_region_table(this)
{
    storage_owner *o = m_owners;
    m_owners_lock.m_word = 0;
    o[0].m_outlet.owner = 0;
    o[1].m_outlet.owner = 0;
    m_requests_lock.m_word = 0;
    m_busy = 0;
    m_state = 0;
    m_blk_size = 0;
    m_irq = 0;
    m_redirect = 0;
    m_announced = false;
    m_plain_table = false;
    memset_stub(o, 0, sizeof m_owners);
    memset_stub(m_requests, 0, sizeof m_requests);
    m_regions = &m_region_table;
}

void storage_device::set_redirect(storage_device *d)
{
    storage_manager *m = m_manager;
    if (m->m_flash_ext_a == 1 || m->m_flash_ext_b == 1)
        m_redirect = d;
    else
        abend("redirection without vflash?");
}

int storage_device::put_ioptes(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f)
{
    int rc = -26;
    iosys_device *bus = get_bus_device();
    if (bus == 0)
        return rc;
    rc = bus->put_ioptes(a, b, bus->m_io_space, d, e, f);
    if (rc != 0) {
        console_puts("virtual int cellos::iosys::storage::storage_device::put_ioptes("
                     "cellos::uint64_t, cellos::uint64_t, cellos::uint64_t, cellos::uint64_t, "
                     "cellos::uint64_t, cellos::uint64_t)");
        console_puts("<< put_ioptes failed: ");
        put_long(rc);
        console_puts("\n");
    }
    return rc;
}

long storage_device::translate_current(u64 addr, u64 size, u64 *real)
{
    lpar *p = t_partition;
    if (p == 0)
        return -11;
    segment_map *m = segments_of((::lpar *)p);
    if (m == 0)
        return -11;
    memory_segment *seg = (memory_segment *)m->get_containing(addr, false);
    if (seg == 0)
        return -11;
    if (seg->m_class_name != g_memory_segment_kind)
        return -3;
    u64 off = addr - seg->m_key;
    if (size != 0 && seg->m_size - off < size)
        return -3;
    page_store *pg = seg->m_store;
    if (pg == 0)
        return -2;
    *real = pg->real(off);
    return 0;
}

int storage_device::reopen(u64 lpar, u64 flags)
{
    u64 auth;
    if (get_lpar_auth_id(lpar, &auth) != 0)
        goto denied;
    if (!m_announced && auth != 0x1070000001000001UL)
        return -6;
    if (m_regions->m_version == 0 && get_type() == 0 && auth != 0x1070000002000001UL
        && auth != 0x1070000001000001UL)
        goto denied;
    m_owner = lpar;
    m_open = true;
    {
        spin_lock::guard g(&m_owners_lock);
        for (long i = 0; i < 2; i++) {
            if (!m_owners[i].m_valid) {
                m_owners[i].m_valid = true;
                m_owners[i].m_lpar = lpar;
                m_owners[i].m_arg = flags;
                return 0;
            }
            if (m_owners[i].m_lpar == lpar)
                return -9;
        }
        return -2;
    }
denied:
    return -4;
}

int storage_device::is_owner(u64 lpar)
{
    spin_lock::guard g(&m_owners_lock);
    int found = 0;
    for (int i = 0; i < 2; i++)
        if (m_owners[i].m_lpar == lpar && m_owners[i].m_valid) {
            found = 1;
            break;
        }
    return found;
}

void storage_device::raise_owners(u32 mask)
{
    spin_lock::guard g(&m_owners_lock);
    for (u64 i = 0; i < 2; i++) {
        if (m_owners[i].m_valid && m_owners[i].m_arg < 0) {
            auto_release_object *out = m_owners[i].m_outlet.owner;
            int has = __builtin_expect(out != 0, 1);
            m_owners[i].m_pending |= mask;
            if (has && __builtin_expect((out->m_count >> 2) != 0, 1))
                io_irq_outlet_raise((io_irq_outlet *)out);
        }
    }
}

long storage_device::delete_region(u64 lpar, u64 region, u64 *tag)
{
    long rc = -16;
    if (has_regions()) {
        spin_lock::guard g(&m_regions_lock);
        int state = m_state;
        m_state = 5;
        rc = m_regions->remove(lpar, region, tag);
        if (rc != 0) {
            m_state = state;
        } else {
            m_acl_lpar = lpar;
            m_acl_region = *tag;
        }
    }
    return rc;
}

int storage_device::create_region(u64 lpar, u64 start, u64 count, u64 unknown, u64 laid,
                                  u64 *region, u64 *tag)
{
    int rc = -16;
    if (has_regions()) {
        spin_lock::guard g(&m_regions_lock);
        int state = m_state;
        m_state = 5;
        rc = m_regions->create(lpar, start, count, unknown, laid, region, tag);
        if (rc != 0) {
            m_state = state;
        } else {
            m_acl_lpar = lpar;
            m_acl_region = *tag;
        }
    }
    return rc;
}

long storage_device::write(u64 lpar, u64 region, u64 start, u64 count, u64 flags,
                           u64 lpar_addr, u64 *tag)
{
    bool raw = (flags & 2) != 0;
    bool direct = (flags & (1UL << 32)) != 0;
    if (!raw && !direct) {
        if (lpar != 0) {
            if (has_regions()) {
                long rc = m_regions->check(lpar, region, flags, flags | 2);
                if (rc != 0)
                    return rc;
            }
            goto auth;
        }
    } else if (lpar != 0) {
    auth:
        u64 auth;
        if (get_lpar_auth_id(lpar, &auth) != 0)
            return -4;
        if ((auth & 0xFF80000000000000UL) != 0 && get_type() == 14
            && ((start & 0x1FF) != 0 || (count & 0x1FF) != 0))
            return -17;
    }
    if ((flags & 0xFFFFFFF800FFFFC1UL) != 0)
        return -17;
    storage_region_slot *info;
    if (direct || raw) {
        storage_regions *rs = m_regions;
        storage_list_node<storage_region_slot> *r;
        if (region == 0) {
            r = rs->m_list.m_head;
        } else {
            if (rs->m_version == 0)
                return -6;
            r = rs->m_list.m_head;
            for (u64 i = region; ; ) {
                r = r->m_next;
                if (r == 0)
                    return -6;
                if (--i == 0)
                    break;
            }
        }
        info = r->m_object;
    } else {
        storage_regions *rs = m_regions;
        if (region != 0 && rs->m_version == 0)
            return -6;
        storage_list_node<storage_region_slot> *r = rs->m_list.m_head;
        u64 i = 0;
        for (;;) {
            if (r->m_object->is_plain()) {
                if (i == region)
                    break;
                i++;
            }
            r = r->m_next;
            if (r == 0)
                return -6;
        }
        info = r->m_object;
    }
    if (info == 0)
        return -6;
    u64 size = info->m_size;
    if (size < count || size - count < start)
        return -17;
    u64 who = lpar;
    if ((flags & (1UL << 33)) != 0)
        who = 0;
    return v41(lpar, who, start + info->m_start, count, flags, lpar_addr, tag);
}

long storage_device::read(u64 lpar, u64 region, u64 start, u64 count, u64 flags,
                          u64 lpar_addr, u64 *tag)
{
    if ((flags & 2) == 0 && (flags & (1UL << 32)) == 0 && lpar != 0 && has_regions()) {
        long rc = m_regions->check(lpar, region, flags, flags | 1);
        if (rc != 0)
            return rc;
    }
    storage_region_slot *info;
    {
    spin_lock::guard g(&m_regions_lock);
    if ((flags & (1UL << 32)) == 0) {
        storage_regions *rs = m_regions;
        if (region != 0 && rs->m_version == 0)
            return -6;
        storage_list_node<storage_region_slot> *r = rs->m_list.m_head;
        u64 i = 0;
        for (;;) {
            if (r->m_object->is_plain()) {
                if (i == region)
                    break;
                i++;
            }
            r = r->m_next;
            if (r == 0)
                return -6;
        }
        info = r->m_object;
    } else {
        storage_regions *rs = m_regions;
        storage_list_node<storage_region_slot> *r;
        if (region != 0) {
            if (rs->m_version == 0)
                return -6;
            r = rs->m_list.m_head;
            for (u64 i = region; i != 0; i--) {
                r = r->m_next;
                if (r == 0)
                    return -6;
            }
        } else {
            r = rs->m_list.m_head;
        }
        info = r->m_object;
    }
    if (info == 0)
        return -6;
    u64 size = info->m_size;
    if (size < count || size - count < start)
        return -17;
    }
    if ((flags & 0xFFFFFFFE00FFFFD9UL) != 0)
        return -17;
    return v40(lpar, lpar, start + info->m_start, count, flags, lpar_addr, tag);
}

int storage_device::connect_outlet(u64 id)
{
    spin_lock::guard g(&m_owners_lock);
    io_irq_outlet *o = (io_irq_outlet *)find_object(id);
    if (o == 0 || o->m_class != g_io_irq_outlet_class)
        return -6;
    bool valid;
    {
        spin_lock::guard og(&o->m_lock);
        valid = o->m_valid;
    }
    if (!valid)
        return -6;
    u64 lpar = t_partition->m_entry.m_id;
    int i;
    if (m_owners[0].m_lpar == lpar && m_owners[0].m_valid)
        i = 0;
    else if (m_owners[1].m_lpar == lpar && m_owners[1].m_valid)
        i = 1;
    else
        return -6;
    storage_owner *w = &m_owners[i];
    auto_release_object *old = w->m_outlet.owner;
    if (old != 0 && (old->m_count >> 2) != 0)
        return -9;
    if (w->m_outlet.owner != 0)
        w->m_outlet.owner->detach(&w->m_outlet);
    o->attach(&w->m_outlet);
    w->m_callback = lf_of(new (sizeof(device_irq_callback))
        irq_callback_node(&o->m_on_eoi, (device_irq_callback *)0, this, &storage_device::on_interrupt));
    return 0;
}

long storage_device::start()
{
    if (m_irq == 0 && has_regions())
        map_reserved(4096, &m_irq, (iosys_mapped_region **)&m_irq_handle, 12, 0xE000000000000000UL);
    m_state = 3;
    u64 irq = 0;
    if (has_regions())
        irq = m_irq;
    return m_regions->read_table(irq);
}

int storage_device::disconnect_outlet(u64 id)
{
    spin_lock::guard g(&m_owners_lock);
    io_irq_outlet *o = (io_irq_outlet *)find_object(id);
    if (o == 0 || o->m_class != g_io_irq_outlet_class)
        return -6;
    bool valid;
    {
        spin_lock::guard og(&o->m_lock);
        valid = o->m_valid;
    }
    if (!valid)
        return -6;
    u64 lpar = t_partition->m_entry.m_id;
    int i;
    if (m_owners[0].m_lpar == lpar && m_owners[0].m_valid)
        i = 0;
    else if (m_owners[1].m_lpar == lpar && m_owners[1].m_valid)
        i = 1;
    else
        return -6;
    storage_owner *w = &m_owners[i];
    auto_release_object *cur = w->m_outlet.owner;
    if (cur == 0 || (cur->m_count >> 2) == 0 || cur != o)
        return -6;
    if (w->m_outlet.owner != 0)
        w->m_outlet.owner->detach(&w->m_outlet);
    o->m_on_eoi.remove(w->m_callback);
    m_owners[i].m_callback = 0;
    return 0;
}

static inline void release_request(storage_device *d, u64 tag)
{
    u64 i = tag & ~(1UL << 63);
    u64 bit = 1UL << i;
    if ((d->m_busy & bit) != 0) {
        d->m_busy &= ~bit;
        if (d->m_requests[i].m_segment != 0)
            d->m_requests[i].m_segment->remove_user();
        d->m_requests[i].m_valid = 0;
        d->m_requests[i].m_lpar = 0;
        d->m_requests[i].m_kind = 0;
    }
}

static inline void reset_vflash(storage_device *d, u64 region)
{
    storage_device *v = d->m_redirect;
    if (v != 0) {
        v->~storage_device();
        d->create_vflash();
        storage_vflash *f = (storage_vflash *)d->m_redirect;
        v = f;
        f->m_region = region;
        storage_regions *rs = f->m_target->m_regions;
        storage_region_slot *info = 0;
        if (rs->m_version != 0) {
            storage_list_node<storage_region_slot> *r = rs->m_list.m_head;
            for (u64 i = region; ; ) {
                r = r->m_next;
                if (r == 0)
                    break;
                if (--i == 0) {
                    info = r->m_object;
                    break;
                }
            }
        }
        v->set_n_blocks(info->m_size);
    }
    v->activate();
}

long storage_device::check_async_status(u64 lpar, u64 tag, u64 *status, u64 how)
{
    u8 kind = how;
    u64 region;
    {
        spin_lock::guard g(&m_requests_lock);
        if (tag > 15)
            return -17;
        storage_request *q = &m_requests[tag];
        if (!q->m_valid || q->m_lpar != lpar || q->m_kind != kind) {
            spin_lock::guard og(&m_owners_lock);
            u64 v;
            if (m_owners[0].m_lpar == lpar && m_owners[0].m_valid && m_owners[0].m_arg < 0
                && (v = swap_zero(&m_owners[0].m_pending)) != 0) {
                *status = v;
                return -13;
            }
            if (m_owners[1].m_lpar == lpar && m_owners[1].m_valid && m_owners[1].m_arg < 0
                && (v = swap_zero(&m_owners[1].m_pending)) != 0) {
                *status = v;
                return -13;
            }
            return -6;
        }
        *status = q->m_tag;
        region = q->m_region;
        release_request(this, tag);
    }
    if (region == 0)
        return 0;
    reset_vflash(this, region);
    return 0;
}

long storage_device::get_async_status(u64 lpar, u64 *tag, u64 *status, u64 how)
{
    u8 kind = how;
    u64 region;
    {
        spin_lock::guard g(&m_requests_lock);
        u64 i;
        for (i = 0; i < 16; i++) {
            storage_request *q = &m_requests[i];
            if (q->m_valid && q->m_lpar == lpar && q->m_kind == kind)
                break;
        }
        if (i == 16) {
            spin_lock::guard og(&m_owners_lock);
            u64 v;
            if ((m_owners[0].m_lpar == lpar && m_owners[0].m_valid && m_owners[0].m_arg < 0
                 && (v = swap_zero(&m_owners[0].m_pending)) != 0)
                || (m_owners[1].m_lpar == lpar && m_owners[1].m_valid && m_owners[1].m_arg < 0
                    && (v = swap_zero(&m_owners[1].m_pending)) != 0)) {
                *tag = ~0UL;
                *status = v;
                return 0;
            }
            return -6;
        }
        *tag = i;
        *status = m_requests[i].m_tag;
        region = m_requests[i].m_region;
        release_request(this, i);
    }
    if (region == 0)
        return 0;
    reset_vflash(this, region);
    return 0;
}

int storage_device::cancel_request(u64 lpar)
{
    get_type();
    spin_lock::guard g(&m_requests_lock);
    storage_request *q = m_requests;
    for (u64 i = 0; i < 16; i++, q++) {
        if (q->m_lpar != lpar)
            continue;
        int rc = abort_request(i);
        if (rc == 0) {
            release_request(this, i);
        } else if (rc == -9) {
        } else if (rc == -6 && q->m_valid) {
            release_request(this, i);
        } else {
            console_puts("cancel_request error :");
            g_console.set_base(16);
            put_long(rc);
            console_puts("\n");
            console_puts(" device_type :");
            g_console.set_base(16);
            put_long(get_type());
            console_puts("\n");
            console_puts(" tag :");
            g_console.set_base(16);
            put_long(i);
            console_puts("\n");
            console_puts(" valid :");
            g_console.set_base(16);
            put_long(q->m_valid);
            console_puts("\n");
            console_puts(" lpar_id :");
            g_console.set_base(16);
            put_long(q->m_lpar);
            console_puts("\n");
        }
    }
    return 0;
}

static inline void complete_request(storage_device *self, storage_device *d, u64 slot, u64 status)
{
    self->m_requests[slot].m_tag = status;
    u64 lpar = self->m_requests[slot].m_lpar;
    self->m_requests[slot].m_valid = 1;
    u64 i;
    if (d->m_owners[0].m_lpar == lpar && d->m_owners[0].m_valid)
        i = 0;
    else if (d->m_owners[1].m_lpar == lpar && d->m_owners[1].m_valid)
        i = 1;
    else
        return;
    auto_release_object *o = d->m_owners[i].m_outlet.owner;
    int has = __builtin_expect(o != 0, 1);
    if (has && __builtin_expect((o->m_count >> 2) != 0, 1))
        io_irq_outlet_raise((io_irq_outlet *)o);
}

void storage_device::on_complete(s64 tag, u64 status)
{
    storage_device *d = this;
    if (tag < 0) {
        storage_device *r = m_redirect;
        if (r == 0)
            abend("no redirected device set");
        d = r;
    }
    int state = d->m_state;
    u64 slot = tag & 0x7FFFFFFFFFFFFFFFUL;
    if (__builtin_expect(state != 4, 0)) {
        if (state == 3) {
            if (d->has_regions()) {
                state = d->m_state;
                if (state == 3) {
                    {
                        spin_lock::guard g(&m_requests_lock);
                        release_request(this, slot);
                    }
                    if (status == 0 && d->m_regions->parse_table() == -9) {
                        d->m_regions->read_table(m_irq);
                        return;
                    }
                    d->m_state = 4;
                    d->m_manager->add_device(d, d->m_id);
                    return;
                }
            } else {
                d->m_state = 4;
                d->m_manager->add_device(d, d->m_id);
                return;
            }
        }
        if (state == 5) {
            d->m_regions->update();
            d->m_state = 4;
            complete_request(this, d, slot, status);
            return;
        } else if (state == 1) {
            d->start();
            return;
        } else if (state == 0) {
            d->m_state = 1;
            d->start();
            return;
        } else {
            abend("invalid storage_device state\n");
        }
    }
    complete_request(this, d, slot, status);
}

int storage_device::confirm_close_common(u64 lpar)
{
    get_type();
    for (u64 i = 0; i < 16; i++) {
        storage_request *q = &m_requests[i];
        if (q->m_lpar != lpar)
            continue;
        int rc = confirm_request(i);
        if (rc == 0) {
            spin_lock::guard g(&m_requests_lock);
            release_request(this, i);
        } else if (rc != -32768) {
            if (rc != -6) {
                console_puts("confirm_close_common.type:");
                g_console.set_base(16);
                put_long(get_type());
                console_puts("\n");
                console_puts(" confirm_status :");
                g_console.set_base(16);
                put_long(rc);
                console_puts("\n");
                console_puts(" tag :");
                g_console.set_base(16);
                put_long(i);
                console_puts("\n");
                console_puts(" valid :");
                g_console.set_base(16);
                put_long(q->m_valid);
                console_puts("\n");
                console_puts(" lpar_id :");
                g_console.set_base(16);
                put_long(q->m_lpar);
                console_puts("\n");
                abend("int cellos::iosys::storage::storage_device::confirm_close_common(cellos::uint64_t)");
            }
            spin_lock::guard g(&m_requests_lock);
            release_request(this, i);
        }
    }
    spin_lock::guard g(&m_owners_lock);
    int i;
    for (i = 0; i < 2; i++)
        if (m_owners[i].m_lpar == lpar && m_owners[i].m_valid)
            break;
    if (i == 2)
        return -6;
    io_irq_outlet *o = (io_irq_outlet *)m_owners[i].m_outlet.owner;
    m_owners[i].m_valid = false;
    m_owners[i].m_lpar = 0;
    if (o != 0 && (o->m_count >> 2) != 0) {
        o->m_on_eoi.remove(m_owners[i].m_callback);
        if (m_owners[i].m_outlet.owner != 0)
            m_owners[i].m_outlet.owner->detach(&m_owners[i].m_outlet);
    }
    return 0;
}

int storage_device::confirm_close(u64 lpar)
{
    get_type();
    int rc = confirm_close_common(lpar);
    if (rc == 0) {
        get_bus_device()->unmap_all(lpar);
        get_bus_device()->release_all(lpar);
    }
    return rc;
}

static inline void release_started(storage_device *d, u64 tag)
{
    spin_lock::guard g(&d->m_requests_lock);
    u64 i = tag & ~(1UL << 63);
    u64 bit = 1UL << i;
    if ((d->m_busy & bit) != 0) {
        d->m_busy &= ~bit;
        if (d->m_requests[i].m_segment != 0)
            d->m_requests[i].m_segment->remove_user();
        d->m_requests[i].m_valid = 0;
        d->m_requests[i].m_lpar = 0;
        d->m_requests[i].m_kind = 0;
    }
}

u64 storage_device::send_device_command(u64 lpar, u64 cmd, u64 cmd_addr, u64 cmd_size,
                                         u64 data_addr, u64 data_size, u64 *tag, u64 flags)
{
    u64 rc;
    {
        spin_lock::guard g(&m_requests_lock);
        rc = alloc_request(tag, lpar, data_addr, data_size, flags);
    }
    if (rc == 0) {
        int r = start_command(lpar, cmd, cmd_addr, cmd_size, data_addr, data_size, tag);
        if (r == 0)
            *tag &= ~(1UL << 63);
        else {
            release_started(this, *tag);
            rc = r;
        }
    }
    return rc;
}

long storage_device::v41(u64 lpar, u64 who, u64 start, u64 count, u64 flags, u64 addr, u64 *tag)
{
    if (get_type() == 14 && lpar != 1) {
        storage_regions *rs = m_regions;
        if (__builtin_expect(rs->m_count > 1, 1)) {
            storage_region_slot *info = 0;
            if (rs->m_version != 0) {
                storage_list_node<storage_region_slot> *r = rs->m_list.m_head;
                long n = 0;
                for (;;) {
                    if (r->m_object->is_plain()) {
                        if (n == 1)
                            break;
                        n++;
                    }
                    r = r->m_next;
                    if (r == 0)
                        break;
                }
                if (r != 0)
                    info = r->m_object;
            }
            if (info->m_start > start)
                return -5;
        }
    }
    u64 size = m_blk_size * count;
    long rc;
    {
        spin_lock::guard g(&m_requests_lock);
        rc = alloc_request(tag, lpar, addr, size, flags);
    }
    if (rc == 0) {
        int r = start_rw(who, start, count, addr, (u32)flags | 8, tag);
        if (r == 0)
            *tag &= ~(1UL << 63);
        else {
            release_started(this, *tag);
            rc = r;
        }
    }
    return rc;
}

long storage_device::v40(u64 lpar, u64 who, u64 start, u64 count, u64 flags, u64 addr, u64 *tag)
{
    u64 size = m_blk_size * count;
    long rc;
    {
        spin_lock::guard g(&m_requests_lock);
        rc = alloc_request(tag, lpar, addr, size, flags);
    }
    if (rc == 0) {
        int r = start_rw(who, start, count, addr, flags, tag);
        if (r == 0)
            *tag &= ~(1UL << 63);
        else {
            release_started(this, *tag);
            rc = r;
        }
    }
    return rc;
}

static inline u64 request_address(iosys_mapped_region *r)
{
    return r->m_region->m_base + r->m_offset;
}

void storage_mirror_device::v27()
{
}

storage_mirror_device::~storage_mirror_device()
{
}

int storage_mirror_device::cancel_request(u64 a)
{
    return storage_device::cancel_request(a);
}

int storage_mirror_device::allocate_io(u64 a, u64 *b, u64 c, u64 d)
{
    iosys_device *bus = get_bus_device();
    int rc = storage_bus_allocate_io(bus, a, b, c);
    if (rc == 0) {
        int rc2 = 0;
        if (m_second != 0) {
            rc2 = storage_bus_allocate_io(m_second, a, b, c);
            if (rc2 != 0)
                bus->release_io(*(u64 *)b);
        }
        return rc2;
    }
    return rc;
}

int storage_mirror_device::release_io(u64 a)
{
    iosys_device *bus = get_bus_device();
    if (m_second != 0)
        m_second->release_io(a);
    return bus->release_io(a);
}

int storage_mirror_device::unmap_io(u64 a, u64 b, u64 c, u64 d, bool e)
{
    iosys_device *bus = get_bus_device();
    int rc = bus->unmap_io(a, b, c, d, e);
    if (rc == 0) {
        int rc2 = 0;
        if (m_second != 0)
            rc2 = m_second->unmap_io(a, b, c, d, e);
        return rc2;
    }
    return rc;
}

int storage_mirror_device::map_io(u64 a, u64 b, u64 c, u64 d, u64 *e)
{
    u64 old = *(u64 *)e;
    iosys_device *bus = get_bus_device();
    int rc = bus->map_io(a, b, c, d, e);
    if (rc == 0) {
        int rc2 = 0;
        if (m_second != 0) {
            rc2 = m_second->map_io(a, b, c, d, e);
            if (rc2 != 0)
                bus->unmap_io(a, b, c, *(u64 *)e, old != 0);
        }
        return rc2;
    }
    return rc;
}

int storage_mirror_device::put_ioptes(u64 a, u64 b, u64, u64 d, u64 e, u64 f)
{
    iosys_device *bus = get_bus_device();
    int rc = bus->put_ioptes(a, b, bus->m_io_space, d, e, f);
    if (rc == 0 && m_second != 0)
        return m_second->put_ioptes(a, b, m_second->m_io_space, d, e, f);
    return rc;
}

int storage_mirror_device::unmap_dma(iosys_mapped_region *a)
{
    iosys_device *bus = get_bus_device();
    int rc = bus->unmap_dma_locked(a);
    if (rc == 0) {
        if (m_second != 0) {
            iosys_mapped_region *r = (iosys_mapped_region *)m_requests_b.find(a);
            this->unlock_dma(r, request_address(r), r->m_size);
            int rc2 = m_second->unmap_dma_locked((u64)r);
            m_requests_b.erase(a);
            return rc2;
        }
        m_requests_b.erase(a);
        return 0;
    }
    return rc;
}

int storage_mirror_device::unmap_dma_at(u64 a, u64 b, iosys_mapped_region *req)
{
    u32 out[4];
    iosys_device *bus = get_bus_device();
    int rc = bus->unmap_dma_range(a, b, req->m_size, out);
    if (rc == 0) {
        if (m_second != 0) {
            iosys_mapped_region *r = (iosys_mapped_region *)m_requests_b.find((u64)req);
            this->unlock_dma(r, request_address(r), r->m_size);
            int rc2 = m_second->unmap_dma_range(a, request_address(r), r->m_size, out);
            m_requests_b.erase((u64)req);
            return rc2;
        }
        m_requests_b.erase((u64)req);
        return 0;
    }
    return rc;
}

int storage_mirror_device::release_dma(iosys_reserved_region *a)
{
    get_type();
    int rc = get_bus_device()->release_dma_locked(a);
    if (rc == 0) {
        if (m_second != 0) {
            int rc2 = m_second->release_dma_locked(m_segments.find(a));
            m_segments.erase(a);
            return rc2;
        }
        m_segments.erase(a);
        return 0;
    }
    return rc;
}

int storage_mirror_device::map_dma_at(iosys_reserved_region *a, u64 b, u64 c, u64 d, iosys_mapped_region **e, u64 f, u64 g)
{
    char out[16];
    iosys_device *bus = get_bus_device();
    int rc = bus->map_dma_at_locked(g, b, d, c, f, (u32 *)out);
    if (rc != 0)
        return rc;
    u64 *tag = (u64 *)e;
    u64 r0 = bus->find_mapped_locked(b);
    *tag = r0;
    if (m_second == 0)
        return m_requests_b.insert(r0, ~0UL);
    iosys_reserved_region *seg = (iosys_reserved_region *)m_segments.find(a);
    u64 addr = b - ((iosys_reserved_region *)a)->m_base + seg->m_base;
    rc = m_second->map_dma_at_locked(g, addr, d, c, f, (u32 *)out);
    if (rc != 0) {
        bus->unmap_dma_range(g, b, c, (u32 *)out);
        return rc;
    }
    iosys_mapped_region *r = (iosys_mapped_region *)m_second->find_mapped_locked(addr);
    if (this->lock_dma(r, request_address(r), c) != 0) {
        m_second->unmap_dma_locked((u64)r);
        bus->unmap_dma_locked(*tag);
    }
    return m_requests_b.insert(*tag, (u64)r);
}

int storage_mirror_device::map_dma(iosys_reserved_region *a, u64 b, u64 c, u64 *d, iosys_mapped_region **e, u64 f, u64)
{
    iosys_device *bus = get_bus_device();
    int rc = bus->map_dma_locked(a, b, c, d, e, f, 0);
    if (rc != 0)
        return rc;
    u64 *tag = (u64 *)e;
    if (m_second == 0) {
        long added = m_requests_b.insert(*tag, ~0UL);
        return added;
    }
    iosys_mapped_region *r;
    rc = m_second->map_dma_locked(m_segments.find(a), b, c, d, (u64)&r, f, 0);
    if (rc != 0) {
        bus->unmap_dma_locked(*tag);
        return rc;
    }
    if (this->lock_dma(r, request_address(r), c) != 0) {
        m_second->unmap_dma_locked((u64)r);
        bus->unmap_dma_locked(*tag);
    }
    long added = m_requests_b.insert(*tag, (u64)r);
    return added;
}

int storage_mirror_device::reserve_dma(u64 a, iosys_reserved_region **b, u64 c, u64 d)
{
    u32 out[2];
    u64 seg;
    u64 *tag = (u64 *)b;
    iosys_device *bus = get_bus_device();
    int rc = bus->reserve_dma_checked(d, a, c, &seg, out);
    if (rc != 0)
        return rc;
    u64 s0 = bus->find_dma_locked(seg);
    *tag = s0;
    if (m_second == 0) {
        long added = m_segments.insert(s0, ~0UL);
        return added;
    }
    rc = m_second->reserve_dma_checked(d, a, c, &seg, out);
    if (rc == 0) {
        long added = m_segments.insert(*tag, m_second->find_dma_locked(seg));
        return added;
    }
    bus->release_dma_locked(*tag);
    return rc;
}

storage_mirror_device::storage_mirror_device(storage_manager *m, u64 a, iosys_device *second)
    : storage_device(m, a), m_second(second)
{
}

iosys_mapped_region *iosys_device_nth_mapped(iosys_device *d, u64 lpar, u32 n)
    __asm__("_ZN12iosys_device10nth_mappedEmi");
iosys_reserved_region *iosys_device_nth_dma(iosys_device *d, u64 lpar, u32 n)
    __asm__("_ZN12iosys_device7nth_dmaEmi");

static inline iosys_mapped_region *mirrored_request(storage_mirror_device *d, u64 a)
{
    iosys_device *b = d->get_bus_device();
    if (b == 0)
        return 0;
    iosys_mapped_region *r = iosys_device_nth_mapped(b, a, 0);
    for (u64 i = 0; r != 0; r = iosys_device_nth_mapped(b, a, ++i))
        if (d->m_requests_b.find((u64)r) != 0)
            return r;
    return 0;
}

int storage_mirror_device::resubmit_requests(u64 a)
{
    iosys_device *bus = get_bus_device();
    if (bus == 0)
        return 0;
    u32 out[4];
    out[0] = 0;
    iosys_mapped_region *r = mirrored_request(this, a);
    while (r != 0) {
        int rc = this->unmap_dma_range(a, request_address(r), r->m_size, (u32 *)out);
        if (rc != 0) {
            bus->print();
            return rc;
        }
        r = mirrored_request(this, a);
    }
    return 0;
}

static inline iosys_reserved_region *mirrored_segment(storage_mirror_device *d, u64 a)
{
    iosys_device *b = d->get_bus_device();
    if (b == 0)
        return 0;
    iosys_reserved_region *s = iosys_device_nth_dma(b, a, 0);
    for (u64 i = 0; s != 0; s = iosys_device_nth_dma(b, a, ++i))
        if (d->m_segments.find((u64)s) != 0)
            return s;
    return 0;
}

int storage_mirror_device::resubmit_segments(u64 a)
{
    iosys_device *bus = get_bus_device();
    if (bus == 0)
        return 0;
    char out[16];
    iosys_reserved_region *s = mirrored_segment(this, a);
    while (s != 0) {
        int rc = this->release_dma_at(a, s->m_base, (u32 *)out);
        if (rc != 0) {
            bus->print();
            return rc;
        }
        s = mirrored_segment(this, a);
    }
    return 0;
}

int storage_mirror_device::confirm_close(u64 lpar)
{
    int rc = confirm_close_common(lpar);
    if (rc != 0)
        return rc;
    rc = resubmit_requests(lpar);
    if (rc != 0)
        return rc;
    return resubmit_segments(lpar);
}

iosys_device *storage_host::get_bus_device()
{
    return 0;
}

u64 storage_host::get_type()
{
    return 31;
}

int storage_host::v44()
{
    return 0;
}

long storage_host::v43()
{
    return 0;
}

int storage_host::notify_added_locked(u64 bus, u64 dev, u64 type, u64 port)
{
    m_added_count++;
    for (storage_session *s = m_sessions.first(); s != 0; s = storage_list<storage_session>::next(s)) {
        if (s->m_lpar != 1)
            m_manager->update_repository(dev);
        if (s->m_flags & 2) {
            u64 *buf = s->m_buffer;
            if (buf != 0 && s->m_added_read < m_added_count) {
                u64 *a = buf + 1;
                u64 *b = a + 1;
                a[0] = bus;
                buf[0] = 1;
                a[1] = dev;
                b[1] = type;
                b[2] = port;
                s->m_buffer = 0;
                s->m_added_read++;
                __asm__ volatile("lwsync" ::: "memory");
                on_complete(s->m_tag, 0);
            }
        }
    }
    return 0;
}

inline storage_session::storage_session()
    : m_lpar(0), m_flags(0), m_changes_read(0), m_added_read(0), m_buffer(0), m_tag(0)
{
    m_free.init();
    m_pending.init();
    for (int i = 0; i < 16; i++)
        m_free.push_back(&m_events[i]);
}

int storage_host::reopen(u64 lpar, u64 flags)
{
    spin_lock::guard g(&m_host_lock);
    int rc = storage_device::reopen(lpar, flags);
    if (rc == 0) {
        storage_session *s = new (std::nothrow) storage_session;
        if (s != 0) {
            s->m_lpar = lpar;
            s->m_flags = 0;
            s->m_changes_read = 0;
            s->m_added_read = 0;
            m_sessions.push_back(s);
        } else {
            rc = -2;
        }
    }
    return rc;
}

storage_host::storage_host(storage_manager *m, u64 a)
    : storage_device(m, a)
{
    m_announced = true;
    m_state = 4;
    m_change_count = 0;
    m_added_count = 0;
}

long storage_host::read(u64 lpar, u64, u64 start, u64 count, u64 flags, u64 lpar_addr,
                        u64 *tag)
{
    spin_lock::guard g(&m_host_lock);
    if (start != 0 || count != 1 || flags != 0)
        return -17;
    storage_session *s = find_session(lpar);
    if (s == 0)
        return -6;
    long rc;
    {
        spin_lock::guard r(&m_requests_lock);
        rc = alloc_request(tag, lpar, lpar_addr, m_blk_size, 0);
    }
    if (rc != 0)
        return rc;
    u64 *buf;
    rc = translate_current(lpar_addr, 512, (u64 *)&buf);
    if (rc != 0)
        return rc;
    if ((s->m_flags & 1) && s->m_changes_read < m_change_count) {
        if (lpar == 1)
            m_manager->update_repository(m_changes[s->m_changes_read].m_dev);
        buf[0] = 0;
        s->m_buffer = 0;
        buf[1] = m_changes[s->m_changes_read].m_bus;
        buf[2] = m_changes[s->m_changes_read].m_dev;
        buf[3] = m_changes[s->m_changes_read].m_type;
        buf[4] = m_changes[s->m_changes_read++].m_port;
        on_complete(*tag, 0);
    } else if ((s->m_flags & 2) && s->m_added_read < m_added_count) {
        if (s->m_lpar != 1)
            m_manager->update_repository(m_changes[s->m_added_read].m_dev);
        buf[0] = 1;
        s->m_buffer = 0;
        buf[1] = m_changes[s->m_added_read].m_bus;
        buf[2] = m_changes[s->m_added_read].m_dev;
        buf[3] = m_changes[s->m_added_read].m_type;
        buf[4] = m_changes[s->m_added_read++].m_port;
        on_complete(*tag, 0);
    } else {
        storage_list_node<storage_event> *n;
        storage_event *e;
        if ((s->m_flags & 4) && (n = s->m_pending.pop_front()) != 0
            && (e = n->m_object) != 0) {
            u64 bus = e->m_bus, dev = e->m_dev, type = e->m_type, port = e->m_port;
            s->m_free.push_back(e);
            buf[0] = 2;
            buf[1] = bus;
            buf[2] = dev;
            buf[4] = port;
            buf[3] = type;
            s->m_buffer = 0;
            on_complete(*tag, 0);
        } else {
            s->m_buffer = buf;
            s->m_tag = *tag;
        }
    }
    return 0;
}

int storage_host::notify_added(u64 bus, u64 dev, u64 type, u64 port)
{
    spin_lock::guard g(&m_host_lock);
    return notify_added_locked(bus, dev, type, port);
}

int storage_host::notify(u64 bus, u64 dev, u64 type, u64 port)
{
    spin_lock::guard g(&m_host_lock);
    int rc = -2;
    if (m_change_count <= 5) {
        m_changes[m_change_count].m_bus = bus;
        m_changes[m_change_count].m_dev = dev;
        m_changes[m_change_count].m_type = type;
        m_changes[m_change_count].m_port = port;
        m_change_count++;
        if (dev == ~1UL)
            notify_added_locked(bus, ~1UL, type, port);
        for (storage_session *s = m_sessions.first(); s != 0; s = storage_list<storage_session>::next(s)) {
            if (s->m_flags & 1) {
                if (s->m_buffer != 0 && s->m_changes_read < m_change_count) {
                    if (s->m_lpar == 1)
                        m_manager->update_repository(dev);
                    u64 *buf = s->m_buffer;
                    buf[0] = 0;
                    s->m_buffer = 0;
                    u64 *a = buf + 1;
                    u64 *b = a + 1;
                    a[0] = m_changes[s->m_changes_read].m_bus;
                    a[1] = m_changes[s->m_changes_read].m_dev;
                    b[1] = m_changes[s->m_changes_read].m_type;
                    b[2] = m_changes[s->m_changes_read].m_port;
                    s->m_changes_read++;
                    __asm__ volatile("lwsync" ::: "memory");
                    on_complete(s->m_tag, 0);
                }
            }
        }
        rc = 0;
    }
    return rc;
}

storage_host::~storage_host()
{
}

int storage_host::close(u64 lpar)
{
    int rc = storage_device::close(lpar);
    if (rc == 0) {
        spin_lock::guard g(&m_host_lock);
        storage_list<storage_session> *l = &m_sessions;
        storage_session *s;
        for (s = l->first(); s != 0; s = storage_list<storage_session>::next(s))
            if (s->m_lpar == lpar)
                break;
        if (s != 0) {
            if (s->m_owner == l)
                l->remove(s);
            delete s;
        } else {
            rc = -6;
        }
    }
    return rc;
}

storage_session::~storage_session()
{
    m_free.clear();
    m_pending.destroy();
}

long storage_host::write(u64 lpar, u64, u64 start, u64 count, u64 flags, u64 lpar_addr,
                         u64 *tag)
{
    if (start != 0 || count != 1 || flags != 0)
        return -17;
    u64 *buf;
    long rc = translate_current(lpar_addr, 512, (u64 *)&buf);
    if (rc != 0)
        return rc;
    if (buf[0] != 0)
        return -17;
    u64 value = buf[1];
    if (lpar == 1) {
        spin_lock::guard g(&m_host_lock);
        rc = -6;
        if (is_owner(1)) {
            storage_session *s = find_session(1);
            if (s != 0) {
                rc = 0;
                s->m_flags = 5;
            } else {
                rc = -32768;
            }
        }
    } else {
        spin_lock::guard g(&m_host_lock);
        rc = -6;
        if (is_owner(lpar)) {
            storage_session *s = find_session(lpar);
            if (s != 0) {
                rc = 0;
                s->m_flags = value;
            } else {
                rc = -32768;
            }
        }
    }
    if (rc != 0)
        return rc;
    {
        spin_lock::guard r(&m_requests_lock);
        rc = alloc_request(tag, lpar, lpar_addr, m_blk_size, 0);
    }
    if (rc == 0)
        on_complete(*tag, 0);
    return rc;
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
