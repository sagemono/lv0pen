#define IO_LIST_UNIT
#include "iosys_device.h"
#include "event_port.h"
#include "console.h"
#include "cellos_std.h"

int lpar_map(u64 lpar, u64 io, u64 shift, u64 size, u64 *ea, u32 *status);
int lpar_unmap(u64 lpar, u64 ea);

long put_iopte(u64 bus, u64 address, u64 real, u64 ioid, u64 flags, int check);

static inline u64 io_page_bytes(u64 shift)
{
    u64 n = 4096;
    if (shift != 12) {
        n = 0x10000;
        if (shift != 16) {
            n = 0x100000;
            if (shift != 20)
                n = shift == 24 ? 0x1000000 : 0;
        }
    }
    return n;
}

static inline u64 contiguous_size(iosys_mapped_region *m, u64 bus)
{
    u64 size = m->m_size;
    u64 at = m->m_region->m_base + m->m_offset;
    u64 n = size;
    if (bus != at)
        n = size - (bus - at);
    for (iosys_mapped_region *prev = m, *p = m->m_prev; p != 0; prev = p, p = p->m_prev) {
        if (prev->bus_address() + prev->m_size != p->bus_address())
            break;
        n += p->m_size;
    }
    return n;
}

int iosys_device::reopen(u64 lpar, u64 flags)
{
    return open(lpar);
}

int iosys_device::io_of(u64 bus, u64 *io)
{
    return -17;
}

u64 iosys_device::page_bytes(u64 shift)
{
    return io_page_bytes(shift);
}

inline void iosys_device::release_dma_of(u64 lpar)
{
    int skip = 0;
    iosys_reserved_region *r = m_dma.m_head;
    while (r != 0) {
        if (r->m_owner != lpar) {
            r = r->m_next;
            continue;
        }
        if (release_dma(r) == -9) {
            r = r->m_next;
            skip++;
            continue;
        }
        int i = 0;
        for (r = m_dma.m_head; r != 0; r = r->m_next) {
            if (r->m_owner != lpar)
                continue;
            if (i == skip)
                break;
            i++;
        }
    }
}

void iosys_device::release_all(u64 lpar)
{
    spin_lock::guard g(&m_lock);
    release_dma_of(lpar);
}

int iosys_device::release_dma_at(u64 lpar, u64 bus, u32 *status)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region *r = find_dma(bus);
    if (r == 0) {
        *status = 3;
        return -6;
    }
    if (r->m_base != bus) {
        *status = 3;
        return -17;
    }
    *status = 0;
    int rc = release_dma(r);
    if (rc != 0) {
        *status = 3;
        return rc;
    }
    return 0;
}

int iosys_device::release_dma_locked(iosys_reserved_region *r)
{
    int rc = -17;
    if (r != 0) {
        spin_lock::guard g(&m_lock);
        rc = release_dma(r);
    }
    return rc;
}

int iosys_device::unmap_dma_range(u64 lpar, u64 bus, u64 size, u32 *status)
{
    spin_lock::guard g(&m_lock);
    iosys_mapped_region *m = find_mapped(bus);
    if (m == 0) {
        *status = 3;
        return -6;
    }
    if (m->m_lock_count != 0) {
        *status = 0;
        return -9;
    }
    if (m->m_region->m_base + m->m_offset != bus) {
        *status = 3;
        return -17;
    }
    u64 msize = m->m_size;
    if (msize != size) {
        *status = 4;
        return -17;
    }
    u64 page = io_page_bytes(find_dma(bus)->m_shift);
    if (bus != bus / page * page) {
        *status = 3;
        return -17;
    }
    if (msize % page != 0) {
        *status = 4;
        return -17;
    }
    *status = 0;
    return unmap_dma_at(lpar, bus, m);
}

int iosys_device::unmap_dma_locked(iosys_mapped_region *m)
{
    int rc = -17;
    if (m != 0) {
        spin_lock::guard g(&m_lock);
        rc = unmap_dma(m);
    }
    return rc;
}

int iosys_device::map_dma_locked(iosys_reserved_region *r, u64 offset, u64 size, u64 *ea,
                                 iosys_mapped_region **out, u64 flags, u64 lpar)
{
    int rc = -17;
    if (r != 0) {
        spin_lock::guard g(&m_lock);
        rc = map_dma(r, offset, size, ea, out, flags, lpar);
    }
    return rc;
}

int iosys_device::reserve_dma_checked(u64 lpar, u64 size, u64 shift, u64 *base, u32 *status)
{
    spin_lock::guard g(&m_lock);
    if (size == 0) {
        *status = 3;
        return -17;
    }
    u64 page;
    if (shift == 12)
        page = 4096;
    else if (shift == 16)
        page = 0x10000;
    else if (shift == 20)
        page = 0x100000;
    else if (shift == 24)
        page = 0x1000000;
    else {
        *status = 4;
        return -17;
    }
    if (size % page != 0) {
        *status = 3;
        return -17;
    }
    *status = 0;
    iosys_reserved_region *r;
    int rc = reserve_dma(size, &r, shift, lpar);
    if (rc != 0)
        return rc;
    *base = r->m_base;
    return 0;
}

int iosys_device::reserve_dma_locked(u64 size, iosys_reserved_region **out, u64 shift, u64 lpar)
{
    spin_lock::guard g(&m_lock);
    int rc = -17;
    if (shift == 12 || shift == 16 || shift == 20 || shift == 24)
        rc = reserve_dma(size, out, shift, lpar);
    return rc;
}

void iosys_device::unmap_all(u64 lpar)
{
    spin_lock::guard g(&m_lock);
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next) {
        iosys_mapped_region *m = r->nth(0);
        while (m != 0) {
            iosys_mapped_region *next = m->m_next;
            if (m->m_lock_count == 0 && m->m_owner == lpar) {
                if (lpar != 0)
                    unmap_dma_at(m_owner, m->m_region->m_base + m->m_offset, m);
                else
                    unmap_dma(m);
            }
            m = next;
        }
    }
}

int iosys_device::reserve_dma(u64 size, iosys_reserved_region **out, u64 shift, u64 lpar)
{
    u64 base;
    int rc = allocate_io(size, &base, shift, lpar);
    if (rc != 0)
        return rc;
    iosys_reserved_region *r = new (std::nothrow) iosys_reserved_region(lpar, base, size, shift, 0);
    if (r == 0) {
        release_io(base);
        return -2;
    }
    *out = r;
    if (m_dma.m_head == 0)
        m_dma.m_head = r;
    else
        m_dma.m_head = io_list<iosys_reserved_region>::with(m_dma.m_head, r);
    return 0;
}

static inline int check_contiguous(iosys_mapped_region *m, u64 bus, u64 size)
{
    if (size > contiguous_size(m, bus))
        return -6;
    return 0;
}

int iosys_device::unlock_dma(iosys_mapped_region *m, u64 bus, u64 size)
{
    int rc = check_contiguous(m, bus, size);
    if (rc != 0)
        return rc;
    iosys_mapped_region *last = size != 0 ? m->m_region->find_bus(bus + size - 1) : m;
    do {
        m->m_lock_count--;
        if (m == last)
            break;
        m = m->m_prev;
    } while (m != 0);
    return 0;
}

int iosys_device::lock_dma(iosys_mapped_region *m, u64 bus, u64 size)
{
    u64 n = contiguous_size(m, bus);
    if (size > n) {
        console_puts("lock_dma_region_critical");
        console_puts(": size ");
        g_console.set_base(16);
        put_long(size);
        console_puts(" larger than contig size ");
        g_console.set_base(16);
        put_long(n);
        console_puts("\n");
        return -6;
    }
    if (size == 0)
        return -17;
    iosys_mapped_region *last = m->m_region->find_bus(bus + size - 1);
    do {
        m->m_lock_count++;
        if (m == last)
            break;
        m = m->m_prev;
    } while (m != 0);
    return 0;
}

iosys_mapped_region *iosys_device::find_mapped(u64 bus)
{
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next)
        if (r->contains_bus(bus))
            return r->find_bus(bus);
    return 0;
}

int iosys_device::put_ioptes(u64 io, u64 ea, u64 ioid, u64 flags, u64 size, u64 page)
{
    u64 end = ea + size;
    while (ea < end) {
        if (put_iopte(0, io, ea, ioid, flags, 0) != 0)
            return -17;
        ea += page;
        io += page;
    }
    return 0;
}

int iosys_device::map_dma_at_locked(u64 lpar, u64 bus, u64 ea, u64 size, u64 flags, u32 *status)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region *r = find_dma(bus);
    if (r == 0) {
        *status = 4;
        return -6;
    }
    if (size == 0) {
        *status = 5;
        return -17;
    }
    if (r->m_size < size) {
        *status = 5;
        return -17;
    }
    if (!r->range_free(bus, size)) {
        *status = 4;
        return -9;
    }
    u64 page = io_page_bytes(r->m_shift);
    if (bus % page != 0) {
        *status = 4;
        return -17;
    }
    if (ea % page != 0) {
        *status = 3;
        return -17;
    }
    if (size % page != 0) {
        *status = 5;
        return -17;
    }
    *status = 0;
    iosys_mapped_region *m = 0;
    return map_dma_at(r, bus, size, ea, &m, flags, lpar);
}

int iosys_device::map_mmio_slot(u64 slot, iosys_mapped_region **out, u64 flags, u64 lpar)
{
    iosys_reserved_region *r;
    if (slot > 7 || (r = m_mmio[slot]) == 0)
        return -17;
    u64 addr = r->m_base;
    u64 size = r->m_size;
    if (!r->range_free(addr, size)) {
        iosys_mapped_region *m = r->find_bus(addr);
        if (m == 0)
            return -32768;
        *out = m;
        return -9;
    }
    u64 ea = 0;
    int rc = map_mmio_region(addr, size, flags, &ea);
    if (rc != 0)
        return rc;
    iosys_mapped_region *m = m_mmio[slot]->map(lpar, addr, size, ea, flags, 0, 0);
    if (m == 0) {
        unmap_mmio_region(addr, ea);
        return -2;
    }
    *out = m;
    m->m_io = ea;
    return rc;
}

iosys_device::~iosys_device()
{
}

iosys_device::iosys_device(u64 id)
    : m_id(id), m_mmio_lock(), m_lock(), m_dma(), m_open_lock(), m_open(false), m_owner(-1), m_io_space(-1)
{
    for (int i = 0; i < 8; i++)
        m_mmio[i] = 0;
}

int iosys_device::release_dma(iosys_reserved_region *r)
{
    iosys_reserved_region *p;
    for (p = m_dma.m_head; p != 0; p = p->m_next)
        if (p == r)
            break;
    if (p == 0)
        return -6;
    if (r->m_mapped.m_head != 0)
        return -9;
    release_io(r->m_base);
    m_dma.m_head = io_list<iosys_reserved_region>::without(m_dma.m_head, r);
    delete r;
    return 0;
}

int iosys_device::unmap_dma(iosys_mapped_region *m)
{
    iosys_reserved_region *r = m->m_region;
    int rc = unmap_io(r->m_base + m->m_offset, m->m_size, r->m_shift, m->m_ea, m->m_flags);
    r->unmap(m);
    return rc;
}

int iosys_device::map_dma(iosys_reserved_region *r, u64 offset, u64 size, u64 *ea,
                          iosys_mapped_region **out, u64 flags, u64 lpar)
{
    u64 bus = offset + r->m_base;
    int rc = -9;
    if (!r->range_free(bus, size))
        return rc;
    u64 io = *ea;
    rc = map_io(bus, size, r->m_shift, flags, &io);
    if (rc != 0)
        return rc;
    bool flag = *ea != 0;
    iosys_mapped_region *m = r->map(lpar, bus, size, io, flags, flag, 0);
    if (m == 0) {
        rc = -2;
        unmap_io(bus, size, r->m_shift, io, flag);
        return rc;
    }
    *out = m;
    *ea = io;
    m->m_io = io;
    return rc;
}

iosys_reserved_region *iosys_device::find_dma(u64 bus)
{
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next)
        if (r->m_base <= bus && r->m_base + r->m_size > bus)
            return r;
    return 0;
}

int iosys_device::unmap_dma_at(u64 lpar, u64 bus, iosys_mapped_region *m)
{
    u64 io = 0;
    int rc = translate(bus, &io);
    if (rc != 0)
        return rc;
    iosys_reserved_region *r = m->m_region;
    u64 ea = m->m_io;
    u64 size = m->m_size;
    u64 page = io_page_bytes(r->m_shift);
    int err = put_ioptes(io, ea, m_io_space, 0x2000000000000000UL, size, page);
    if (err != 0) {
        class lpar *p = t_partition;
        if (p != 0 && p->m_entry.m_id != lpar && p->m_entry.m_id == 1)
            err &= m->m_owner != lpar ? -1 : 0;
    }
    r->unmap(m);
    return err;
}

int iosys_device::map_dma_at(iosys_reserved_region *r, u64 bus, u64 size, u64 ea,
                             iosys_mapped_region **out, u64 flags, u64 lpar)
{
    u64 io = 0;
    u64 page = io_page_bytes(r->m_shift);
    int rc = translate(bus, &io);
    if (rc != 0)
        return rc;
    rc = put_ioptes(io, ea, m_io_space, flags, size, page);
    if (rc != 0)
        return rc;
    iosys_mapped_region *m = r->map(lpar, bus, size, ea, flags, 1, 0);
    if (m == 0) {
        rc = -2;
        put_ioptes(io, ea, m_io_space, 0x2000000000000000UL, size, page);
        return rc;
    }
    *out = m;
    m->m_io = ea;
    return rc;
}

int iosys_device::is_open()
{
    spin_lock::guard g(&m_open_lock);
    return m_open;
}

iosys_mapped_region *iosys_device::nth_mapped(u64 lpar, int n)
{
    spin_lock::guard g(&m_lock);
    int i = 0;
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next) {
        for (iosys_mapped_region *m = r->nth(0); m != 0; m = m->m_next)
            if (m->m_owner == lpar && n == i++)
                return m;
    }
    return 0;
}

void iosys_device::add_mmio(u64 slot, u64 addr, u64 size)
{
    spin_lock::guard g(&m_mmio_lock);
    map_mmio(addr, size);
    if (m_mmio[slot] == 0)
        m_mmio[slot] = new (std::nothrow) iosys_reserved_region(0, addr, size, 20, 0);
}

int iosys_device::map_mmio_slot_locked(u64 slot, iosys_mapped_region **out, u64 flags)
{
    spin_lock::guard g(&m_mmio_lock);
    return map_mmio_slot(slot, out, flags, 0);
}

int iosys_device::open(u64 lpar)
{
    spin_lock::guard g(&m_open_lock);
    int rc = -9;
    if (!m_open) {
        rc = 0;
        m_open = true;
        m_owner = lpar;
    }
    return rc;
}

int iosys_device::is_owner(u64 lpar)
{
    spin_lock::guard g(&m_open_lock);
    int r = 0;
    if (m_open) {
        bool other = lpar != m_owner;
        r = !other;
    }
    return r;
}

void iosys_device::print()
{
    console_puts("device : 0x");
    g_console.set_base(16);
    put_number((u64)this, 16, 16);
    console_puts("\n");
    console_puts("reserved region object size : 0x");
    g_console.set_base(16);
    put_long(sizeof(iosys_reserved_region));
    console_puts("\n");
    console_puts("mapped region object size : 0x");
    g_console.set_base(16);
    put_long(sizeof(iosys_mapped_region));
    console_puts("\n");
    console_puts("#  MMIO regions\n");
    for (int i = 0; i < 8; i++)
        if (m_mmio[i] != 0)
            m_mmio[i]->print();
    console_puts("#  DMA regions\n");
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next)
        r->print();
    console_puts("\n");
}

iosys_mapped_region *iosys_device::find_mapped_locked(u64 bus)
{
    spin_lock::guard g(&m_lock);
    return find_mapped(bus);
}

iosys_mapped_region *iosys_device::find_mapped_ea(u64 ea)
{
    spin_lock::guard g(&m_lock);
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next)
        if (r->contains_ea(ea))
            return r->find_ea(ea);
    return 0;
}

iosys_reserved_region *iosys_device::find_dma_locked(u64 bus)
{
    spin_lock::guard g(&m_lock);
    return find_dma(bus);
}

bool iosys_device::has_ea(u64 ea)
{
    spin_lock::guard g(&m_lock);
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next)
        if (r->contains_ea(ea))
            return true;
    return false;
}

u64 iosys_device::bus_address(u64 ea)
{
    spin_lock::guard g(&m_lock);
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next)
        if (r->contains_ea(ea))
            return r->bus_address(ea);
    return 0;
}

iosys_reserved_region *iosys_device::nth_dma(u64 lpar, int n)
{
    spin_lock::guard g(&m_lock);
    iosys_reserved_region *r;
    u32 i = 0;
    for (r = m_dma.m_head; r != 0; r = r->m_next)
        if (r->m_owner == lpar) {
            if (i == n)
                break;
            i++;
        }
    return r;
}

int iosys_device::v18(u64 lpar)
{
    if (lpar == 0) {
        spin_lock::guard g(&m_lock);
        for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next)
            ;
    }
    return 12;
}

u64 iosys_device::bus_of(u64 lpar, u64 ea)
{
    spin_lock::guard g(&m_lock);
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next) {
        iosys_mapped_region *m = r->find(lpar, ea);
        if (m != 0)
            return m->bus_address() + (ea - m->m_ea);
    }
    return 0;
}

u64 iosys_device::contiguous_of(u64 lpar, u64 ea)
{
    spin_lock::guard g(&m_lock);
    for (iosys_reserved_region *r = m_dma.m_head; r != 0; r = r->m_next) {
        iosys_mapped_region *m = r->find(lpar, ea);
        if (m != 0) {
            return contiguous_size(m, m->bus_address() + (ea - m->m_ea));
        }
    }
    return 0;
}

int iosys_device::unmap_mmio_to(u64 lpar, u64 ea, u32 *status)
{
    spin_lock::guard g(&m_mmio_lock);
    for (int i = 0; i != 8; i++) {
        iosys_reserved_region *r = m_mmio[i];
        iosys_mapped_region *m = r->find(lpar, ea);
        if (m != 0) {
            int rc = lpar_unmap(lpar, ea);
            m->m_region->unmap(m);
            *status = 3;
            return rc;
        }
    }
    *status = 3;
    return -6;
}

int iosys_device::map_mmio_to(u64 lpar, u64 bus, u64 size, u64 shift, u64 *io, u64 *ea,
                              u32 *status)
{
    spin_lock::guard g(&m_mmio_lock);
    u64 i;
    iosys_reserved_region *r;
    for (i = 0; i != 8; i++) {
        r = m_mmio[i];
        if (r != 0 && r->m_base == bus)
            break;
    }
    if (i == 8) {
        *status = 3;
        return -17;
    }
    if (size == 0 || r->m_size < size) {
        *status = 4;
        return -17;
    }
    if (shift != 12 && shift != 16 && shift != 20 && shift != 24) {
        *status = 5;
        return -17;
    }
    u64 a = 0;
    if (io_of(bus, &a) != 0) {
        *status = 3;
        return -17;
    }
    u64 e;
    int rc = lpar_map(lpar, a, shift, size, &e, status);
    if (rc != 0)
        return rc;
    iosys_mapped_region *m = m_mmio[i]->map(lpar, m_mmio[i]->m_base, size, e, shift, 1, 1);
    if (m == 0) {
        rc = -2;
        lpar_unmap(lpar, e);
        *status = 0;
        return rc;
    }
    *status = 0;
    m->m_io = e;
    *ea = e;
    *io = a;
    return rc;
}

int iosys_device::release(iosys_mapped_region *m)
{
    iosys_reserved_region *r = *(iosys_reserved_region **)((char *)m + 0x48);
    if (m != 0) {
        spin_lock::guard g(&m_lock);
        unmap_dma(m);
    }
    int rc = -17;
    if (r != 0) {
        spin_lock::guard g(&m_lock);
        rc = release_dma(r);
    }
    return rc;
}

int iosys_device::map_reserved(u64 size, u64 *ea, iosys_mapped_region **out, u64 shift, u64 flags)
{
    iosys_reserved_region *r;
    int rc;
    {
        spin_lock::guard g(&m_lock);
        rc = -17;
        if (shift == 12 || shift == 16 || shift == 20 || shift == 24)
            rc = reserve_dma(size, &r, shift, 0);
    }
    if (rc != 0)
        return rc;
    rc = -17;
    if (r == 0)
        return rc;
    {
        spin_lock::guard g(&m_lock);
        rc = map_dma(r, 0, size, ea, out, flags, 0);
    }
    if (rc != 0 && r != 0) {
        spin_lock::guard g(&m_lock);
        release_dma(r);
    }
    return rc;
}

void iosys_device::release_mmio(u64 lpar)
{
    for (int i = 0; i != 8; i++) {
        spin_lock::guard g(&m_mmio_lock);
        if (m_mmio[i] == 0)
            continue;
        unmap_mmio(m_mmio[i]->m_base);
        if (m_mmio[i] != 0) {
            delete m_mmio[i];
            m_mmio[i] = 0;
        }
    }
}

void iosys_device::unmap_mmio_of(u64 lpar)
{
    spin_lock::guard g(&m_mmio_lock);
    for (int i = 0; i != 8; i++) {
        if (m_mmio[i] == 0)
            continue;
        iosys_mapped_region *m;
        while ((m = m_mmio[i]->m_mapped.m_head) != 0 && m->m_owner == lpar) {
            if (lpar != 0) {
                lpar_unmap(m_owner, m->m_io);
                m->m_region->unmap(m);
                continue;
            }
            int j;
            for (j = 0; j != 8; j++)
                if (m_mmio[j] != 0 && m_mmio[j]->nth(0) == m)
                    break;
            if (j == 8 || m->m_owner != 0)
                continue;
            u64 bus = m->m_region->m_base + m->m_offset;
            u64 e = m->m_ea;
            m_mmio[j]->unmap(m);
            unmap_mmio_region(bus, e);
        }
    }
}

class dma_guard {
public:
    spin_lock *m_lock;
    u32 m_msr;

    dma_guard(spin_lock *l) : m_lock(l)
    {
        register u64 msr __asm__("r0");
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&m_lock->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(m_lock->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    ~dma_guard()
    {
        spin_lock *l = m_lock;
        u32 msr = m_msr;
        __asm__ volatile("lwsync" ::: "memory");
        l->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
    }
};

int iosys_device::close(u64 lpar)
{
    spin_lock::guard g(&m_open_lock);
    if (!m_open || m_owner != lpar)
        return -11;
    u64 owner = m_owner;
    unmap_all(owner);
    {
        dma_guard d(&m_lock);
        release_dma_of(owner);
    }
    unmap_mmio_of(owner);
    m_open = false;
    m_owner = -1;
    return 0;
}

int iosys_device::unmap_mmio_mapping(iosys_mapped_region *m)
{
    if (m == 0)
        return -17;
    spin_lock::guard g(&m_mmio_lock);
    u64 j;
    for (j = 0; j != 8; j++)
        if (m_mmio[j] != 0 && m == m_mmio[j]->nth(0))
            break;
    if (j == 8)
        return -6;
    int rc = 0;
    if (m->m_owner == 0) {
        u64 e = m->m_ea;
        u64 bus = m->m_region->m_base + m->m_offset;
        m_mmio[j]->unmap(m);
        rc = unmap_mmio_region(bus, e);
    }
    return rc;
}
