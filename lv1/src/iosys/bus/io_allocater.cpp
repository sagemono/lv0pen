#define IO_LIST_UNIT
#include "io_allocater.h"
#include "io_space.h"
#include "console.h"
#include "spin_lock.h"
#include "cellos_std.h"

static spin_lock g_io_allocater_lock;

class io_allocater::region : public io_list_node<region> {
public:
    u64 m_base;
    u64 m_size;
    u64 m_shift;
    io_list<chunk> m_chunks;
    u64 m_count;
    u64 m_segsize;
    u64 m_page_size;

    region(u64 lpar, u64 base, u64 count, u64 segsize, u64 shift)
        : io_list_node<region>(lpar, base), m_base(base), m_size(segsize * count),
          m_shift(shift), m_chunks(), m_count(count), m_segsize(segsize), m_page_size(io_page_size(shift))
    {
    }
    virtual ~region();

    inline int find_space(u64 size, u64 *offset);
    inline chunk *take(u64 lpar, u64 address, u64 size);
};

class io_allocater::chunk : public io_list_node<chunk> {
public:
    u64 m_offset;
    u64 m_size;
    region *m_region;

    chunk(u64 lpar, u64 offset, u64 size, region *r)
        : io_list_node<chunk>(lpar, offset), m_offset(offset), m_size(size), m_region(r) { }
    u64 address() { return m_region->m_base + m_offset; }
};

static inline io_allocater::chunk *with_chunk(io_allocater::chunk *head, io_allocater::chunk *n)
{
    io_allocater::chunk *first = head;
    io_allocater::chunk *p = first;
    while (!(p->m_key > n->m_key)) {
        if (p->m_next == 0) {
            io_allocater::chunk *next = p->m_next;
            p->m_next = n;
            n->m_prev = p;
            n->m_next = next;
            return first;
        }
        p = p->m_next;
    }
    if (p == first)
        first = n;
    io_allocater::chunk *prev = p->m_prev;
    if (prev != 0)
        prev->m_next = n;
    n->m_prev = prev;
    n->m_next = p;
    p->m_prev = n;
    return first;
}

inline io_allocater::~io_allocater()
{
    console_puts("~io_allocater()\n");
    for (;;) {
        io_list_node<region> *n = m_regions.m_head;
        if (n == 0)
            break;
        region *r = static_cast<region *>(n);
        m_regions.m_head = io_list<region>::without(m_regions.m_head, r);
        delete r;
    }
}

void io_allocater::segments(u64 lpar, u64 size, u64 shift, u64 *count, u64 *segsize)
{
    *count = 1;
    *segsize = size;
}

int io_allocater::allocate_segments(u64 lpar, u64 size, u64 shift, u64 *base, u64 *count,
                                    u64 *segsize)
{
    return -20;
}

int io_allocater::release_segments(u64 base, u64 count, u64 segsize)
{
    return -20;
}

__attribute__((used)) inline u64 io_page_size(u64 shift)
{
    if (shift == 12)
        return 0x1000;
    if (shift == 16)
        return 0x10000;
    if (shift == 20)
        return 0x100000;
    if (shift == 24)
        return 0x1000000;
    return 0x1000;
}

int valid_io_page_shift(u64 shift)
{
    return shift == 12 || shift == 16 || shift == 20 || shift == 24;
}

void internal_io_allocater::segments(u64 lpar, u64 size, u64 shift, u64 *count, u64 *segsize)
{
    if (size > 0x10000000)
        size = 0x10000000;
    u64 seg = 0x80000;
    if (size > 0x80000)
        seg = size;
    *count = 1;
    *segsize = seg;
}

io_allocater::region::~region()
{
    chunk *c = m_chunks.m_head;
    while (c != 0) {
        chunk *next = c->m_next;
        delete c;
        c = next;
    }
    m_chunks.m_head = 0;
}

external_io_allocater::external_io_allocater(u64 base, u64 size, u64 lpar1_base,
                                             u64 lpar1_size, u64 scale)
    : io_allocater(base, size), m_lpar1_base(lpar1_base), m_lpar1_size(lpar1_size),
      m_scale(scale)
{
}

internal_io_allocater::internal_io_allocater(u64 base, u64 size)
    : io_allocater(base, size)
{
}

int internal_io_allocater::allocate_segments(u64 lpar, u64 size, u64 shift, u64 *base,
                                             u64 *count, u64 *segsize)
{
    u64 address = 0;
    u64 n = 0;
    u64 seg = 0;
    u64 rc;
    u64 first = 0;
    segments(lpar, size, shift, &n, &seg);
    for (u64 i = 0; i < n; i++) {
        rc = allocate_io_segment_at(m_base, m_size, 0, seg, shift, &address);
        if (rc != 0)
            goto failed;
        first = address;
    }
    *base = first;
    *count = n;
    *segsize = seg;
    return 0;
failed:
    console_puts("allocate_io_segment_internal error:0x");
    g_console.set_base(16);
    put_long(rc);
    console_puts("\n");
    console_puts(" base_address : 0x");
    g_console.set_base(16);
    put_long(m_base);
    console_puts(" region_size  : 0x");
    g_console.set_base(16);
    put_long(m_size);
    console_puts(" size         : 0x");
    g_console.set_base(16);
    put_long(seg);
    console_puts(" page_size    : ");
    g_console.set_base(10);
    put_long(shift);
    console_puts("\n");
    return -2;
}

void external_io_allocater::segments(u64 lpar, u64 size, u64 shift, u64 *count, u64 *segsize)
{
    u64 n;
    u64 seg;
    if (lpar == 1) {
        if (size > 0x10000000)
            size = 0x10000000;
        seg = 0x100000;
        if (size > 0x100000)
            seg = size;
        n = 1;
    } else if (size > 0xFFFFFFF) {
        n = size >> 28;
        if (size & 0xFFFFFFF)
            n++;
        seg = 0x10000000;
    } else {
        u64 page = io_page_size(shift);
        if (m_scale == 0)
            seg = page > size ? page : size;
        else
            seg = page > size ? page * m_scale : size * m_scale;
        if (seg > 0x10000000)
            seg = 0x10000000;
        n = 1;
    }
    *count = n;
    *segsize = seg;
}

int internal_io_allocater::release_segments(u64 base, u64 count, u64 segsize)
{
    for (u64 i = 0; i != count; i++) {
        release_io_segment(0, base, 0, 0);
        base += segsize;
    }
    return 0;
}

int external_io_allocater::release_segments(u64 base, u64 count, u64 segsize)
{
    for (u64 i = 0; i != count; i++) {
        release_io_segment(0, base, 0, 0);
        base += segsize;
    }
    return 0;
}

#define REPORT_SEGMENT_ERROR(rc, lpar, base, size, seg, shift) \
    do { \
        console_puts("allocate_io_segment error:0x"); \
        g_console.set_base(16); \
        put_long(rc); \
        console_puts("\n"); \
        console_puts(" lpar_id      : "); \
        g_console.set_base(10); \
        put_long(lpar); \
        console_puts(" base_address : 0x"); \
        g_console.set_base(16); \
        put_long(base); \
        console_puts(" region_size  : 0x"); \
        g_console.set_base(16); \
        put_long(size); \
        console_puts(" size         : 0x"); \
        g_console.set_base(16); \
        put_long(seg); \
        console_puts(" page_size    : "); \
        g_console.set_base(10); \
        put_long(shift); \
        console_puts("\n"); \
    } while (0)

int external_io_allocater::allocate_segments(u64 lpar, u64 size, u64 shift, u64 *base,
                                             u64 *count, u64 *segsize)
{
    u64 address = 0;
    u64 n = 0;
    u64 seg = 0;
    u64 first = 0;
    segments(lpar, size, shift, &n, &seg);
    u64 last = 0;
    u64 rc;
    u64 i;
    for (i = 0; i < n; i++) {
        if (lpar == 1) {
            rc = allocate_partition_io_segment_at(1, m_lpar1_base, m_lpar1_size, 0, seg, shift,
                                                  false, &address);
            if (rc != 0)
                goto failed_lpar1;
        } else {
            rc = allocate_partition_io_segment_at(lpar, m_base, m_size, 0, seg, shift, false,
                                                  &address);
            if (rc != 0)
                goto failed;
        }
        if (i == 0)
            first = address;
        else if (last + 0x10000000 != address) {
            release_io_segment(0, address, 0, 0);
            u64 j = 0;
            do {
                release_io_segment(0, last, 0, 0);
                j++;
                last -= seg;
            } while (j < i);
            console_puts("external_io_allocater can't allocate continuous IO region for GOS\n");
            return -2;
        }
        last = address;
    }
    *base = first;
    *count = n;
    *segsize = seg;
    return 0;
failed_lpar1:
    REPORT_SEGMENT_ERROR(rc, 1, m_lpar1_base, m_lpar1_size, seg, shift);
    goto undo;
failed:
    REPORT_SEGMENT_ERROR(rc, lpar, m_base, m_size, seg, shift);
undo:
    for (u64 j = 0; j != i; j++) {
        release_io_segment(0, last, 0, 0);
        last -= seg;
    }
    return -2;
}

int io_allocater::release(u64 lpar, u64 address)
{
    spin_lock::guard g(&g_io_allocater_lock);
    region *r;
    for (r = m_regions.m_head; r != 0; r = r->m_next)
        if (address >= r->m_base && r->m_base + r->m_size > address)
            break;
    if (r == 0)
        return -6;
    chunk *c;
    for (c = r->m_chunks.m_head; c != 0; c = c->m_next) {
        u64 start = c->address();
        if (address >= start && start + c->m_size > address)
            break;
    }
    if (c == 0)
        return -6;
    r->m_chunks.m_head = io_list<chunk>::without(r->m_chunks.m_head, c);
    delete c;
    if (r->m_chunks.m_head == 0) {
        u64 base = r->m_base;
        u64 count = r->m_count;
        u64 segsize = r->m_segsize;
        m_regions.m_head = io_list<region>::without(m_regions.m_head, r);
        delete r;
        release_segments(base, count, segsize);
    }
    return 0;
}

inline int io_allocater::region::find_space(u64 size, u64 *offset)
{
    chunk *c = m_chunks.m_head;
    if (c == 0) {
        if (m_size < size)
            return -2;
        *offset = 0;
        return 0;
    }
    u64 align = size < m_page_size ? m_page_size : size;
    u64 end = c->address() + c->m_size;
    if (align != 0 && (end & (align - 1)) != 0)
        end = (end & -align) + align;
    u64 off = end - m_base;
    if (off > m_size)
        return -2;
    for (c = c->m_next; c != 0; c = c->m_next) {
        u64 start = c->address();
        if (start >= end && start - end >= size) {
            *offset = off;
            return 0;
        }
        end = start + c->m_size;
        if (align != 0 && (end & (align - 1)) != 0)
            end = (end & -align) + align;
        off = end - m_base;
        if (m_size < off)
            return -2;
    }
    if (m_size - off < size)
        return -2;
    *offset = off;
    return 0;
}

inline io_allocater::chunk *io_allocater::region::take(u64 lpar, u64 address, u64 size)
{
    if (address < m_base || address + size > m_base + m_size)
        return 0;
    for (chunk *c = m_chunks.m_head; c != 0; c = c->m_next) {
        u64 rel = address - m_base;
        if (size == 0)
            continue;
        if (rel < c->m_offset) {
            if (rel + size > c->m_offset)
                return 0;
        } else if (c->m_offset + c->m_size > rel)
            return 0;
    }
    chunk *n = new (std::nothrow) chunk(lpar, address - m_base, size, this);
    if (m_chunks.m_head == 0)
        m_chunks.m_head = n;
    else
        m_chunks.m_head = with_chunk(m_chunks.m_head, n);
    return n;
}

int io_allocater::allocate(u64 lpar, u64 size, u64 shift, u64 *address)
{
    u64 addr;
    u64 count = 0;
    u64 segsize = 0;
    spin_lock::guard g(&g_io_allocater_lock);
    bool created = false;
    region *r;
    int rc = -6;
    u64 off = 0;
    for (r = m_regions.m_head; r != 0; r = r->m_next) {
        if (r->m_owner != lpar || r->m_shift != shift)
            continue;
        rc = r->find_space(size, &off);
        if (rc == 0)
            break;
    }
    if (rc != 0) {
        if (allocate_segments(lpar, size, shift, &addr, &count, &segsize) != 0)
            return -2;
        u64 base = addr;
        u64 n_segments = count;
        u64 seg = segsize;
        r = new (std::nothrow) region(lpar, base, n_segments, seg, shift);
        if (r == 0) {
            release_segments(addr, count, segsize);
            return -2;
        }
        if (m_regions.m_head == 0)
            m_regions.m_head = r;
        else
            m_regions.m_head = io_list<region>::with(m_regions.m_head, r);
        created = true;
    } else
        addr = off + r->m_base;

    if (r->take(lpar, addr, size) != 0) {
        *address = addr;
        return 0;
    }
    if (created) {
        m_regions.m_head = io_list<region>::without(m_regions.m_head, r);
        delete r;
        release_segments(addr, count, segsize);
    }
    return -2;
}

internal_io_allocater::~internal_io_allocater()
{
    console_puts("~internal_io_allocater()\n");
}

external_io_allocater::~external_io_allocater()
{
    console_puts("~external_io_allocater()\n");
}
