#define SO_HASH_UNIT
#define SO_HASH_SWAP_ASM
#include "so_hash.h"

static inline u32 so_swap32(u32 x)
{
    u32 r;
    __asm__("rotlwi %0,%1,8\n\trlwimi %0,%1,24,0,7\n\trlwimi %0,%1,24,16,23"
            : "=&r"(r) : "r"(x));
    return r;
}
u32 g_so_key_bits = so_swap32(192);

static inline u32 fetch_add32(volatile u32 *p, int d)
{
    u32 old, v;
    __asm__ volatile("1: lwarx %0,0,%2\n\tadd %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(v) : "r"(p), "r"(d) : "cr0", "memory");
    return old;
}

void so_hash::added()
{
    u32 n = fetch_add32(&m_count, 1);
    if (n != 0 && (n & -n) == n && n > 15) {
        int log2 = m_log2;
        if (log2 > 0)
            return;
        if (log2 + 3 <= 31 - __builtin_clz(n + 1)) {
            u32 old;
            __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                             : "=&r"(old) : "r"(&m_log2), "r"(log2), "r"(log2 + 1) : "cr0", "memory");
        }
    }
}

inline so_position so_hash::find(so_node *start, u32 key)
{
    u64 *link = &start->m_next;
    u64 cur;
    for (;;) {
        cur = *link;
        so_node *n = (so_node *)(cur & ~1UL);
        if (n == 0)
            break;
        u64 next = n->m_next;
        int marked = next & 1;
        if (!marked) {
            if (n->m_key >= key)
                break;
            link = &n->m_next;
            continue;
        }
        if (cas64(link, (u64)n, next & ~1UL) != (u64)n)
            goto changed;
        n->release();
    }
    so_position pos;
    pos.link = link;
    pos.cur = cur;
    return pos;
changed:
    so_position none;
    none.cur = 0;
    none.link = 0;
    return none;
}

so_node::~so_node()
{
}

so_hash::~so_hash()
{
    if (m_dir[0] != 0) {
        so_node *cur = m_dir[0]->m_buckets[0];
        while (cur != m_head) {
            so_node *n = cur;
            cur = (so_node *)(n->m_next & ~1UL);
            n->release();
        }
    }    m_head.reset();
    so_ref<so_segment> *p = m_dir + 29;
    for (;;) {
        if (p == m_dir)
            break;
        --p;
        p->reset();
    }
}

void so_hash::removed()
{
    atomic_add32(&m_count, -1);
}

so_node *so_hash::first()
{
    if (m_dir[0] == 0)
        return 0;
    so_node *n = m_dir[0]->m_buckets[0];
    for (;;) {
        u32 k = n->m_key & 3;
        if (k == 3)
            return 0;
        u64 next = n->m_next;
        int marked = next & 1;
        if (k == 1 && !marked)
            return n;
        n = (so_node *)(next & ~1UL);
    }
}

so_step so_iterator_next(so_position *it)
{
    so_node *n = (so_node *)(*it->link & ~1UL);
    while (n != 0) {
        u64 next = n->m_next;
        int marked = next & 1;
        if (!marked) {
            it->link = &n->m_next;
            it->cur = next;
            return so_step_node;
        }
        if (cas64(it->link, (u64)n, next & ~1UL) != (u64)n)
            return so_step_changed;
        n->release();
        n = (so_node *)(*it->link & ~1UL);
    }
    return so_step_end;
}

so_hash::so_hash()
    : m_count(0), m_status(0), m_log2(0)
{
    memset_stub(m_dir, 0, sizeof m_dir);
    so_segment *seg = (so_segment *)std::malloc(184);
    if (seg != 0) {
        new (seg) so_segment;
        seg->m_size = 16;
        memset_stub(seg->m_buckets, 0, sizeof seg->m_buckets);
    }
    m_dir[0] = seg;
    so_segment *d = m_dir[0];
    if (d == 0) {
        m_status = 1;
        return;
    }
    u32 last = reverse_bits(~g_so_key_bits);
    m_log2 = 1;
    so_node *head = new (std::nothrow) so_node;
    if (head == 0) {
        m_status = 1;
        m_dir[0] = 0;
        return;
    }
    head->m_next = 0;
    head->m_key = last | 3;
    m_head = head;
    for (u32 key = 0xF0000000;; key -= 0x10000000) {
        so_node *n = new (std::nothrow) so_node;
        if (n == 0) {
            m_status = 1;
            return;
        }
        n->m_next = (u64)head;
        n->m_key = key;
        d->m_buckets[reverse_bits(key)] = n;
        head = n;
        n->add_ref();
        if (key == 0)
            return;
    }
}

static inline void atomic_or64(u64 *p, u64 bits)
{
    u64 old, v;
    __asm__ volatile("1: ldarx %0,0,%2\n\tor %1,%0,%3\n\tstdcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(v) : "r"(p), "r"(bits) : "cr0", "memory");
}

static inline u32 parent_of(u32 b)
{
    u32 lz;
    __asm__("cntlzw %0,%1" : "=r"(lz) : "r"(b));
    return b & ~(1U << (31 - lz));
}

static inline so_segment *add_segment(so_ref<so_segment> *slot, u32 size)
{
    so_segment *s = (so_segment *)std::malloc((size - 1) * sizeof(so_node *) + 64);
    if (s == 0)
        return 0;
    new (s) so_segment;
    s->m_size = size;
    memset_stub(s->m_buckets, 0, size * sizeof(so_node *));
    so_segment *seg = (so_segment *)cas64((u64 *)&slot->m_ptr, 0, (u64)s);
    s->add_ref();
    if (seg != 0)
        s->release();
    else
        seg = s;
    return seg;
}

so_node *so_hash::insert_dummy(u32 b, int dir, unsigned int index)
{
    u32 key = reverse_bits(b);
    u32 parent = b & ~(1U << (31 - __builtin_clz(b)));
    so_node *dummy = 0;
    for (;;) {
        so_position pos = find(bucket(parent, false), key);
        if (pos.link == 0)
            continue;
        so_node *n = (so_node *)(pos.cur & ~1UL);
        if (dummy == 0) {
            dummy = new (std::nothrow) so_node;
            if (dummy == 0)
                return 0;
            dummy->m_next = 0;
            dummy->m_key = key;
        }
        dummy->m_next = (u64)n;
        dummy->add_ref();
        if (cas64(pos.link, (u64)n, (u64)dummy) != (u64)n) {
            dummy->release();
            continue;
        }
        so_segment *seg = m_dir[dir];
        if (__builtin_expect(seg == 0, 0)) {
            u32 size = 1U << (dir + 3);
            seg = (so_segment *)std::malloc((size - 1) * sizeof(so_node *) + 64);
            if (seg == 0)
                return 0;
            new (seg) so_segment;
            seg->m_size = size;
            memset_stub(seg->m_buckets, 0, size * sizeof(so_node *));
            so_segment *old = (so_segment *)cas64((u64 *)&m_dir[dir].m_ptr, 0, (u64)seg);
            seg->add_ref();
            if (old != 0) {
                seg->release();
                seg = old;
            }
        }
        u64 *slot = (u64 *)&seg->m_buckets[index];
        if (cas64(slot, 0, (u64)dummy) != 0)
            continue;
        if (m_dir[dir] == seg)
            return dummy;
        if (cas64(slot, (u64)dummy, 0) != (u64)dummy)
            continue;
        atomic_or64(&dummy->m_next, 1);
    }
}

so_node *so_hash::bucket(u32 i, bool lookup_only)
{
    u32 b = i & ((1U << (m_log2 + 3)) - 1);
    if (b <= 15)
        return m_dir[0]->m_buckets[b];
    int top = 31 - __builtin_clz(b);
    int dir = top - 3;
    so_segment *seg = m_dir[dir];
    if (seg != 0 || (!lookup_only && (seg = add_segment(&m_dir[dir], 1U << top)) != 0)) {
        u64 index = b - (1U << top);
        so_node *n = seg->m_buckets[index];
        if (n != 0)
            return n;
        if (!lookup_only && (n = insert_dummy(b, dir, index)) != 0)
            return n;
    }
    for (u32 p = parent_of(b);; p = parent_of(p)) {
        so_node *n = bucket(p, lookup_only);
        if (n != 0)
            return n;
    }
}
