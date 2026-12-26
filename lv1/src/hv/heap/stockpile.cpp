#include "heap.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_static.h"

const int stockpile::chunk_order;

void stockpile::dump()
{
    console_puts("[stockpile@");
    put_number((u64)this, 16, 16);
    console_puts("\n  budget@");
    put_number((u64)m_budget, 16, 16);
    console_puts("\n  residual = ");
    put_number(m_budget->residual, 16, 16);
    console_puts("\n  used = ");
    put_number(m_budget->used, 16, 16);
    console_puts("\n  buffer = ");
    m_buffer.dump();
    console_puts("]\n");
}

void stockpile::add_region(u64 address, int order)
{
    if (__builtin_expect(order >= chunk_order, 0)) {
        m_parent->free(address, order);
        m_budget->give_back(1UL << order);
        return;
    }
    u64 chunk = address & ~((1UL << chunk_order) - 1);
    m_buffer.free(address, order);
    if (__builtin_expect(m_buffer.allocate_at(chunk, chunk_order) != 0, 0)) {
        m_parent->free(chunk, chunk_order);
        m_budget->give_back(1UL << chunk_order);
    }
}

stockpile::stockpile(buddy_allocator *parent, budget *b, buddy_allocator::list *lists)
    : m_parent(parent),
      m_buffer(parent->m_base, lists, parent->m_size_order, 12, chunk_order),
      m_budget(b)
{
}

void *stockpile::allocate(int order)
{
    if (__builtin_expect(m_parent->m_max_order < order, 0))
        return 0;
    if (__builtin_expect(order < chunk_order, 1)) {
        void *p = m_buffer.allocate(order);
        if (__builtin_expect(p != 0, 1))
            return p;
    }
    int chunk = std::max(chunk_order, order);
    u64 bytes = 1UL << chunk;
    if (__builtin_expect(!m_budget->take(bytes), 0))
        return 0;
    void *p = m_parent->allocate(chunk);
    if (__builtin_expect(p == 0, 0)) {
        m_budget->give_back(bytes);
        return p;
    }
    if (__builtin_expect(chunk > order, 1)) {
        u64 size = 1UL << order;
        m_buffer.add_range((u64)((char *)p + size), (u64)((char *)p + bytes));
    }
    return p;
}

static inline u64 largest_block(u64 start, u64 n)
{
    u64 bit = 1UL << (63 - __builtin_clzl(n));
    u64 size = n & bit;
    if (__builtin_expect(start == 0, 0))
        return size;
    u64 align = start & -start;
    u64 top = n & bit;
    return std::min(top, align);
}

void stockpile::add_range(u64 start, u64 end)
{
    for (u64 n = end - start; n != 0; ) {
        u64 size = largest_block(start, n);
        add_region(start, 63 - __builtin_clzl(size));
        start += size;
        n -= size;
    }
}
