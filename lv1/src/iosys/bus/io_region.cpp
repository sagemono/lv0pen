#define IO_LIST_UNIT
#include "iosys_device.h"
#include "console.h"
#include "cpu.h"
#include "cellos_std.h"

void iosys_udelay(long us)
{
    long end = time_usec() + us;
    __asm__ volatile("mr 1,1");
    while (end > time_usec())
        ;
    __asm__ volatile("mr 2,2");
}

void iosys_delay(long ms)
{
    long end = time_msec() + ms;
    __asm__ volatile("mr 1,1");
    while (end > time_msec())
        ;
    __asm__ volatile("mr 2,2");
}

inline bool iosys_reserved_region::is_free(u64 addr, u64 size)
{
    if (addr < m_base || addr + size > m_base + m_size)
        return false;
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next) {
        u64 off = addr - m_base;
        if (size == 0)
            continue;
        if (off < m->m_offset) {
            if (off + size > m->m_offset)
                return false;
        } else if (m->m_offset + m->m_size > off) {
            return false;
        }
    }
    return true;
}

bool iosys_reserved_region::range_free(u64 addr, u64 size)
{
    if (addr < m_base || addr + size > m_base + m_size)
        return false;
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next) {
        u64 off = addr - m_base;
        if (size == 0)
            continue;
        if (off < m->m_offset) {
            if (off + size > m->m_offset)
                return false;
        } else if (m->m_offset + m->m_size > off) {
            return false;
        }
    }
    return true;
}

void iosys_reserved_region::unmap(iosys_mapped_region *m)
{
    if (m_mapped.m_head == 0)
        return;
    m_mapped.m_head = io_list<iosys_mapped_region>::without(m_mapped.m_head, m);
    delete m;
}

void iosys_mapped_region::print()
{
    console_puts("# mapped reg busaddr:0x");
    g_console.set_base(16);
    put_long(m_offset + m_region->m_base);
    console_puts(" ea:0x");
    g_console.set_base(16);
    put_long(m_ea);
    console_puts(" size:0x");
    g_console.set_base(16);
    put_long(m_size);
    console_puts(" lpar:");
    g_console.set_base(10);
    put_long(m_owner);
    console_puts(" lock_count:");
    g_console.set_base(10);
    put_long(m_lock_count);
    console_puts("\n");
}

iosys_reserved_region::~iosys_reserved_region()
{
    iosys_mapped_region *m = m_mapped.m_head;
    while (m != 0) {
        iosys_mapped_region *next = m->m_next;
        delete m;
        m = next;
    }
    m_mapped.m_head = 0;
}

static inline bool maps_ea(iosys_mapped_region *m, u64 ea)
{
    return m->m_ea <= ea && m->m_ea + m->m_size > ea;
}

static inline bool maps_bus(iosys_mapped_region *m, u64 bus)
{
    u64 a = m->m_region->m_base + m->m_offset;
    return a <= bus && a + m->m_size > bus;
}

u64 iosys_reserved_region::bus_address(u64 ea)
{
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next)
        if (maps_ea(m, ea))
            return m->bus_address() + (ea - m->m_ea);
    return 0;
}

iosys_mapped_region *iosys_reserved_region::nth(u64 n)
{
    iosys_mapped_region *m = m_mapped.m_head;
    for (u64 i = 0; m != 0; i++) {
        if (i == n)
            break;
        m = m->m_next;
    }
    return m;
}

iosys_mapped_region *iosys_reserved_region::find(u64 lpar, u64 ea)
{
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next)
        if (m->m_owner == lpar && maps_ea(m, ea))
            return m;
    return 0;
}

iosys_mapped_region *iosys_reserved_region::find_ea(u64 ea)
{
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next)
        if (maps_ea(m, ea))
            return m;
    return 0;
}

bool iosys_reserved_region::contains_ea(u64 ea)
{
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next)
        if (maps_ea(m, ea))
            return true;
    return false;
}

iosys_mapped_region *iosys_reserved_region::find_bus(u64 bus)
{
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next)
        if (maps_bus(m, bus))
            return m;
    return 0;
}

bool iosys_reserved_region::contains_bus(u64 bus)
{
    for (iosys_mapped_region *m = m_mapped.m_head; m != 0; m = m->m_next)
        if (maps_bus(m, bus))
            return true;
    return false;
}

bool iosys_mapped_region::precedes(iosys_mapped_region *other)
{
    bool later = other->m_key < m_key;
    return !later;
}

iosys_reserved_region::iosys_reserved_region(u64 lpar, u64 base, u64 size, u64 a, u64 b)
    : io_list_node<iosys_reserved_region>(lpar, base), m_40(b), m_base(base), m_size(size), m_shift(a)
{
    m_mapped.m_head = 0;
}

void iosys_reserved_region::print()
{
    iosys_mapped_region *m = m_mapped.m_head;
    console_puts("reserved reg:0x");
    g_console.set_base(16);
    put_long(m_base);
    console_puts(" lpar:");
    g_console.set_base(10);
    put_long(m_owner);
    console_puts("\n");
    for (; m != 0; m = m->m_next)
        m->print();
}

iosys_mapped_region *iosys_reserved_region::map(u64 lpar, u64 addr, u64 size, u64 ea, u64 unused, bool flags,
                                    int unchecked)
{
    if (unchecked == 0 && !is_free(addr, size))
        return 0;
    iosys_mapped_region *m = new (std::nothrow) iosys_mapped_region(lpar, addr - m_base, size, ea, flags, this);
    if (m_mapped.m_head == 0)
        m_mapped.m_head = m;
    else
        m_mapped.m_head = io_list<iosys_mapped_region>::with(m_mapped.m_head, m);
    return m;
}
