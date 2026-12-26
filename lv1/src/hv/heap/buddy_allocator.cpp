#include "heap.h"
#include "console.h"
#include "cellos_std.h"

static inline u64 level_offset(int size_order, int min_order, int order)
{
    u64 first = 1UL << (size_order - min_order - 6);
    if (order <= size_order - 6)
        return first * 2 - ((first * 2) >> (order - min_order));
    return first * 2 + (order - size_order + 6) - 1;
}

static inline u64 largest_block(u64 start, u64 n)
{
    u64 bit = 1UL << (63 - __builtin_clzl(n));
    if (__builtin_expect(start == 0, 0))
        return n & bit;
    return std::min(n & bit, start & -start);
}

static inline u64 bit_of(u64 index)
{
    u64 bit = index % 64;
    return 1UL << (64 - 1 - bit);
}

static inline void push(buddy_allocator::list *head, buddy_allocator::list *node)
{
    buddy_allocator::list *first = head->next;
    node->prev = head;
    node->next = first;
    first->prev = node;
    head->next = node;
}

static inline void unlink(buddy_allocator::list *node)
{
    buddy_allocator::list *next = node->next;
    buddy_allocator::list *prev = node->prev;
    next->prev = prev;
    prev->next = next;
}

struct list_iterator {
    buddy_allocator::list *node;

    list_iterator(buddy_allocator::list *l) : node(l) {}
    bool operator!=(const list_iterator &o) const { return node != o.node; }
    list_iterator &operator++()
    {
        node = node->next;
        return *this;
    }
};

u64 buddy_allocator::free_bytes()
{
    spin_lock::lock guard(&m_lock);
    u64 bytes = 0;
    int levels = m_max_order - m_min_order + 1;
    for (int i = 0; i < levels; i++) {
        list *head = &m_free[i];
        u64 size = 1 << (m_min_order + i);
        for (list_iterator l(head->next); l != list_iterator(head); ++l)
            bytes += size;
    }
    return bytes;
}

void buddy_allocator::dump()
{
    console_puts("buddy_allocator@");
    put_number((u64)this, 16, 16);
    console_puts("\n  free list:");
    int levels = m_max_order - m_min_order + 1;
    for (int i = 0; i < levels; i++) {
        list *head = &m_free[i];
        if (__builtin_expect(head->next != head, 0)) {
            console_puts("\n    2^");
            put_number(m_min_order + i, 10, 0);
            console_puts(": ");
            for (list *l = head->next; l != head; l = l->next) {
                put_number((u64)l, 16, 16);
                console_puts(" ");
            }
        }
    }
    console_puts("\n  free block bitmap:");
    for (int i = 0; i < levels; i++) {
        int order = m_min_order + i;
        u64 offset = level_offset(m_size_order, m_min_order, order);
        u64 words = ((1UL << (m_size_order - order)) + 63) >> 6;
        bool shown = false;
        for (u64 w = 0; w < words; w++) {
            u64 bits = m_bitmap[offset + w];
            if (bits == 0)
                continue;
            u64 index = w * 64;
            for (int b = 63; b != 0; b--, index++) {
                if ((bits >> b) & 1) {
                    if (!shown) {
                        console_puts("\n    2^");
                        shown = true;
                        put_number(order, 10, 0);
                        console_puts(": ");
                    }
                    put_number((u64)(m_base + (index << order)), 16, 16);
                    console_puts(" ");
                }
            }
        }
    }
    console_puts("\n");
}

buddy_allocator::buddy_allocator(char *base, list *lists, int size_order, int min_order, int max_order)
{
    int levels = max_order - min_order + 1;
    m_base = base;
    m_free = lists;
    m_bitmap = (u64 *)(lists + levels);
    m_size_order = size_order;
    m_min_order = min_order;
    m_max_order = max_order;
    memset_stub(m_bitmap, 0, level_offset(size_order, min_order, max_order + 1) * sizeof(u64));
    for (int i = 0; i < levels; i++) {
        m_free[i].next = &m_free[i];
        m_free[i].prev = &m_free[i];
    }
}

u64 buddy_allocator::metadata_size(int size_order, int min_order, int max_order)
{
    return (max_order - min_order + 1) * sizeof(list) + level_offset(size_order, min_order, max_order + 1) * sizeof(u64);
}

inline bool buddy_allocator::is_free(u64 address, int order)
{
    u64 i = (address - (u64)m_base) >> order;
    return m_bitmap[level_offset(m_size_order, m_min_order, order) + (i >> 6)] & bit_of(i);
}

inline void buddy_allocator::insert(u64 address, int order)
{
    u64 i = (address - (u64)m_base) >> order;
    push(&m_free[order - m_min_order], (list *)address);
    m_bitmap[level_offset(m_size_order, m_min_order, order) + (i >> 6)] |= bit_of(i);
}

inline void buddy_allocator::remove(u64 address, int order)
{
    u64 i = (address - (u64)m_base) >> order;
    unlink((list *)address);
    m_bitmap[level_offset(m_size_order, m_min_order, order) + (i >> 6)] &= ~bit_of(i);
}

void buddy_allocator::free(u64 address, int order)
{
    spin_lock::lock guard(&m_lock);
    for (; order < m_max_order; order++) {
        u64 buddy = address ^ (1UL << order);
        if (!is_free(buddy, order)) {
            insert(address, order);
            return;
        }
        remove(buddy, order);
        address &= ~(1UL << order);
    }
    insert(address, order);
}

inline void buddy_allocator::insert_range(u64 start, u64 end)
{
    u64 max_block = 1UL << m_max_order;
    for (u64 n = end - start; n != 0; ) {
        u64 size = std::min(max_block, largest_block(start, n));
        insert(start, 63 - __builtin_clzl(size));
        start += size;
        n -= size;
    }
}

inline void *buddy_allocator::take(int level, int order)
{
    spin_lock::lock guard(&m_lock);
    if (__builtin_expect(m_size_order < level, 0))
        return 0;
    list *head = &m_free[level - m_min_order];
    list *b = head->next;
    if (b == head)
        return 0;
    list *next = b->next;
    next->prev = head;
    head->next = next;
    remove((u64)b, level);
    if (__builtin_expect(order < level, 0))
        insert_range((u64)b + (1UL << order), (u64)b + (1UL << level));
    return b;
}

void *buddy_allocator::allocate(int order)
{
    int max = m_max_order;
    for (int level = order; level <= max; level++) {
        void *p = take(level, order);
        if (__builtin_expect(p != 0, 1))
            return p;
    }
    return 0;
}

void *buddy_allocator::allocate_at(u64 address, int order)
{
    spin_lock::lock guard(&m_lock);
    int max = m_max_order;
    for (int level = order; level <= max; level++) {
        u64 block = address & -(1UL << level);
        if (is_free(block, level)) {
            remove(block, level);
            if (order < level)
                insert_range(block + (1UL << order), block + (1UL << level));
            return (void *)address;
        }
    }
    return 0;
}

void buddy_allocator::add_range(u64 start, u64 end)
{
    spin_lock::lock guard(&m_lock);
    insert_range(start, end);
}
