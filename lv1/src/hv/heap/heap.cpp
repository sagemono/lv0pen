#include "heap.h"
#include "cellos_std.h"
#include "console.h"
#include "once.h"
#include "unit_static.h"

heap *g_heaps[63];
static once<spin_lock> s_heaps_lock;
u64 g_heap_check;

u64 heap_check_param();

extern "C" void *memset(void *, int, unsigned long) __asm__("_Z11memset_stubPvim");

static inline u64 chunk_size(u64 head)
{
    return head & heap::SIZE_MASK;
}

static inline heap::chunk *chunk_at(heap::chunk *p, u64 offset)
{
    return (heap::chunk *)((char *)p + offset);
}

static inline void unlink(heap::chunk *p)
{
    heap::chunk *bk = p->bk;
    heap::chunk *fd = p->fd;
    bk->fd = fd;
    fd->bk = bk;
}

void heap::add_pages(void *pages, u64 size, give_back_fn give_back, stockpile *pool)
{
    chunk *p = (chunk *)pages;
    chunk *bin = (chunk *)((char *)&m_bins[0] - 16);
    segment *list = &m_segments;
    u64 csize = size - 64;
    segment *seg = (segment *)chunk_at(p, csize);
    p->fd = bin;
    seg->head = m_tag | 64 | LAST;
    seg->size = size;
    seg->pool = pool;
    p->prev_size = 0;
    chunk *bk = bin->bk;
    chunk *first = list->fd;
    p->bk = bk;
    bin->bk = p;
    seg->bk = list;
    p->head = csize | m_tag | PIU;
    seg->fd = first;
    seg->give_back = give_back;
    first->bk = seg;
    seg->prev_size = csize;
    list->fd = seg;
    bk->fd = p;
    seg->base = p;
}

void heap::print_head(u64 head)
{
    put_number(head, 16, 16);
    console_puts("(#");
    put_number(head >> 58, 16, 16);
    console_puts(", ");
    put_number(chunk_size(head), 16, 16);
    if (head & PIU)
        console_puts(", piu");
    if (head & LAST)
        console_puts(", last");
    console_puts(")");
}

static inline heap::chunk *bin_at(heap::chunk **bins, int i)
{
    return (heap::chunk *)((char *)&bins[i * 2] - 16);
}

bool heap::allocate_from_bins(u64 nb, int idx, void **out)
{
    chunk *bin = bin_at(m_bins, idx);
    int block = idx / 64;
    u64 bit = 1UL << (idx % 64);
    u64 map = m_binmap[block];
    for (;;) {
        if (map < bit || bit == 0) {
            do {
                if (++block >= 1)
                    return false;
            } while ((map = m_binmap[block]) == 0);
            bin = bin_at(m_bins, block * 64);
            bit = 1;
        }
        while ((bit & map) == 0) {
            bin = chunk_at(bin, 16);
            bit <<= 1;
        }
        chunk *victim = bin->fd;
        if (victim == bin) {
            m_binmap[block] = map &= ~bit;
            bin = chunk_at(bin, 16);
            bit <<= 1;
        } else {
            u64 head = victim->head;
            u64 size = chunk_size(head);
            u64 rsize = size - nb;
            unlink(victim);
            if (__builtin_expect(rsize > 31, 1)) {
                chunk *rem = chunk_at(victim, nb);
                victim->head = (head & ~SIZE_MASK) | nb;
                chunk *unsorted = bin_at(m_bins, 0);
                chunk *bk = unsorted->bk;
                rem->bk = bk;
                rem->fd = unsorted;
                rem->head = rsize | m_tag | PIU;
                chunk_at(rem, rsize)->prev_size = rsize;
                unsorted->bk = rem;
                bk->fd = rem;
                if (nb <= 255)
                    m_last_remainder = rem;
            } else
                chunk_at(victim, size)->head |= PIU;
            *out = &victim->fd;
            return true;
        }
    }
}

bool heap::sort_unsorted(u64 nb, void **out)
{
    chunk *unsorted = bin_at(m_bins, 0);
    chunk *victim;
    u64 mask = m_tag | 15;
    while (__builtin_expect((victim = unsorted->fd) != unsorted, 1)) {
        u64 size = chunk_size(victim->head);
        unlink(victim);
        if (__builtin_expect(size == nb, 0)) {
            chunk_at(victim, size)->head |= PIU;
            *out = &victim->fd;
            return true;
        }
        if (__builtin_expect(size <= 255, 1)) {
            int idx = ((size - 32) >> 4) + 1;
            chunk *bin = bin_at(m_bins, idx);
            victim->bk = bin;
            chunk *fd = bin->fd;
            m_binmap[idx / 64] |= 1UL << (idx & 63);
            victim->fd = fd;
            bin->fd = victim;
            fd->bk = victim;
        } else {
            int log = 63 - __builtin_clzl(size);
            int i = log * 4 - 17 + ((size >> (log - 2)) & 3);
            int idx = std::min(38, i);
            chunk *bin = bin_at(m_bins, idx);
            chunk *fwd = bin->fd;
            if (__builtin_expect(fwd == bin, 1))
                m_binmap[idx / 64] |= 1UL << (idx & 63);
            else
                for (; __builtin_expect(fwd->head <= (nb | mask), 1); fwd = fwd->fd)
                    if (__builtin_expect(fwd == bin, 0))
                        break;
            chunk *fd = fwd->fd;
            victim->bk = fwd;
            victim->fd = fd;
            fwd->fd = victim;
            fd->bk = victim;
        }
    }
    return false;
}

void heap::statistics(u64 *out)
{
    u64 total = 0;
    u64 free = 0;
    for (chunk *s = m_segments.fd; s != &m_segments; s = s->fd) {
        segment *seg = (segment *)s;
        total += seg->size;
        chunk *c = seg->base;
        u64 head;
        do {
            head = c->head;
            if (!(head & PIU))
                free += c->prev_size;
            c = chunk_at(c, chunk_size(head));
        } while (!(head & LAST));
    }
    for (int i = 0; i < NQUEUES; i++)
        for (chunk *c = m_queue[i]; c != 0; c = c->fd)
            free += chunk_size(c->head);
    for (int i = 0; i < NCACHES; i++)
        for (chunk *c = m_cache[i]; c != 0; c = c->fd) {
            u64 sz = chunk_size(c->head);
            free += sz;
        }
    out[1] = free;
    out[0] = total;
}

static inline int log2(u64 x)
{
    u64 n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(x));
    return 63 - n;
}

void heap::dump()
{
    console_puts("heap #");
    put_number(m_tag >> 58, 10, 0);
    console_puts(" @ ");
    put_number((u64)this, 16, 16);
    put_char('\n');
    if (m_last_remainder != 0) {
        console_puts("  last remainder: ");
        put_number((u64)m_last_remainder, 16, 16);
        put_char('\n');
    }
    for (int i = 0; i < NQUEUES; i++) {
        if (m_queue[i] == 0)
            continue;
        console_puts("  Queue #");
        put_number(i, 10, 0);
        console_puts(" (");
        put_number(32 + i * 16, 10, 0);
        console_puts(" bytes)\n");
        for (chunk *c = m_queue[i]; c != 0; c = c->fd) {
            console_puts("    ");
            put_number((u64)c, 16, 16);
            console_puts(": ");
            print_head(c->head);
            put_char('\n');
        }
    }
    for (int i = 0; i < NCACHES; i++) {
        if (m_cache[i] == 0)
            continue;
        console_puts("  Cache #");
        put_number(i, 10, 0);
        console_puts(" (");
        put_number(32 + i * 16, 10, 0);
        console_puts(" bytes)\n");
        for (chunk *c = m_cache[i]; c != 0; c = c->fd) {
            console_puts("    ");
            put_number((u64)c, 16, 16);
            console_puts(": ");
            print_head(c->head);
            console_puts("\n");
        }
    }
    for (chunk *s = m_segments.fd; s != &m_segments; s = s->fd) {
        segment *seg = (segment *)s;
        console_puts(seg->give_back != 0 ? "  Releasable " : "  ");
        console_puts("Block @ ");
        put_number((u64)seg->base, 16, 16);
        console_puts(", 0x");
        put_number(seg->size, 16, 16);
        if (seg->size != 0 && (seg->size & -seg->size) == seg->size) {
            console_puts("(=2^");
            put_number(log2(seg->size), 10, 0);
            console_puts(")");
        }
        console_puts("bytes\n");
        chunk *c = seg->base;
        u64 head;
        do {
            console_puts("    ");
            put_number((u64)c, 16, 16);
            console_puts(" ");
            print_head(c->head);
            console_puts("\n");
            head = c->head;
            c = chunk_at(c, chunk_size(head));
        } while (!(head & LAST));
    }
    for (int i = 0; i < NBINS; i++) {
        chunk *bin = bin_at(m_bins, i);
        if (bin->fd == bin)
            continue;
        console_puts("  Bin #");
        put_number(i, 10, 0);
        console_puts(" (");
        if (i == 0)
            console_puts("unsorted");
        else if (i <= 14) {
            put_number((i + 1) * 16, 10, 0);
            console_puts(" bytes");
        } else if (i == 38)
            console_puts("large");
        else {
            int j = i - 15;
            int shift = (j >> 2) + 6;
            u64 base = 1UL << ((j >> 2) + 8);
            put_number(base + ((j & 3) << shift), 10, 0);
            console_puts(" - ");
            put_number(base + (((j & 3) + 1) << shift), 10, 0);
            console_puts(" bytes");
        }
        console_puts(")\n");
        for (chunk *c = bin->fd; c != bin; c = c->fd) {
            console_puts("    ");
            put_number((u64)c, 16, 16);
            console_puts("\n");
        }
    }
}

heap::heap()
    : m_fill(0), m_free_fill(0), m_queue(), m_cache(), m_bins(), m_tag(0),
      m_last_remainder(0), m_segments(), m_binmap(), m_pending(false)
{
    int slot;
    {
        spin_lock::guard g(s_heaps_lock.get());
        for (slot = 0; slot < 63; slot++)
            if (g_heaps[slot] == 0)
                break;
        if (slot < 63)
            g_heaps[slot] = this;
    }
    m_tag = (u64)slot << 58;
    memset_stub(m_queue, 0, sizeof m_queue);
    memset_stub(m_cache, 0, sizeof m_cache);
    for (int i = 0; i < NBINS; i++) {
        chunk *bin = bin_at(m_bins, i);
        bin->bk = bin->fd = bin;
    }
    segment *list = &m_segments;
    list->fd = list->bk = list;
    m_binmap[0] = 0;
    g_heap_check = heap_check_param();
}

inline void heap::release(chunk *p)
{
    u64 head = p->head;
    u64 size = chunk_size(head);
    if (!(head & PIU)) {
        u64 prev = p->prev_size;
        p = chunk_at(p, -prev);
        size += prev;
        unlink(p);
        head = p->head;
    }
    chunk *next = chunk_at(p, size);
    u64 nhead = next->head;
    if (!(nhead & LAST)) {
        u64 nsize = chunk_size(nhead);
        chunk *after = chunk_at(next, nsize);
        u64 ahead = after->head;
        u64 piu = ahead & PIU;
        if (piu != 0)
            goto insert;
        unlink(next);
        size += nsize;
        next = after;
        nhead = ahead;
        if (!(nhead & LAST))
            goto insert;
    }
    {
        segment *seg = (segment *)next;
        if (seg->base == p) {
            unlink(seg);
            if (seg->give_back != 0)
                seg->give_back(p, seg->size, seg->pool);
            return;
        }
    }
insert:
    chunk *bin = bin_at(m_bins, 0);
    chunk *bk = bin->bk;
    p->fd = bin;
    p->head = (head & ~SIZE_MASK) | size | PIU;
    p->bk = bk;
    next->prev_size = size;
    next->head = nhead & ~PIU;
    bin->bk = p;
    bk->fd = p;
}

static inline heap::chunk *take_all(heap::chunk **p)
{
    heap::chunk *old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tstdcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(p), "r"(0) : "cr0", "memory");
    return old;
}

static inline void push(heap::chunk **list, heap::chunk *p)
{
    heap::chunk *old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tstd %0,0(%2)\n\tlwsync\n\tstdcx. %3,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(list), "b"(&p->fd), "r"(p) : "cr0", "memory");
}

static inline void fill(void *p, u64 size, u64 pattern)
{
    u64 *q = (u64 *)p;
    for (u64 n = size / 8; --n != 0; )
        *q++ = pattern;
}

void heap::free(void *mem)
{
    chunk *p = (chunk *)((char *)mem - 16);
    u64 head = p->head;
    u64 size = chunk_size(head);
    u64 tag = head & TAG_MASK;
    if (__builtin_expect(m_free_fill != 0, 0) && __builtin_expect(mem != 0, 1))
        fill(mem, size, m_free_fill);
    if (__builtin_expect(m_tag != tag, 0)) {
        heap *owner = g_heaps[tag >> 58];
        u64 i = (size - 32) >> 4;
        int q = __builtin_expect(i > 16, 0) ? 16 : i;
        push(&owner->m_queue[q], p);
        __asm__ volatile("lwsync" ::: "memory");
        owner->m_pending = true;
        return;
    }
    if (__builtin_expect(size > 272, 0)) {
        release(p);
        return;
    }
    int i = (size - 32) >> 4;
    m_pending = true;
    p->fd = m_cache[i];
    m_cache[i] = p;
}

__attribute__((used)) inline void heap::drain()
{
    m_pending = false;
    chunk *next;
    for (chunk *c = take_all(&m_queue[16]); c != 0; c = next) {
        next = c->fd;
        release(c);
    }
    for (int i = 15; ; i--) {
        chunk *c = m_cache[i];
        m_cache[i] = 0;
        for (; c != 0; c = next) {
            next = c->fd;
            release(c);
        }
        for (c = take_all(&m_queue[i]); c != 0; c = next) {
            next = c->fd;
            release(c);
        }
        if (i == 0)
            break;
    }
}

void *heap::allocate(u64 nb)
{
    if (__builtin_expect(g_heap_check != 0, 0))
        check_allocation_size(nb, g_heap_check, m_tag >> 58);
    long small = nb <= 272;
    int ci = (nb - 32) >> 4;
    int sidx = ci + 1;
    for (;;) {
        void *result = 0;
        if (__builtin_expect(small, 1) && __builtin_expect(m_cache[ci] != 0, 0)) {
            chunk *c = m_cache[ci];
            m_cache[ci] = c->fd;
            return &c->fd;
        }
        int idx;
        if (nb <= 255) {
            chunk *bin = bin_at(m_bins, sidx);
            chunk *victim = bin->bk;
            if (__builtin_expect(victim != bin, 0)) {
                chunk *bck = victim->bk;
                result = &victim->fd;
                bin->bk = bck;
                bck->fd = bin;
                chunk_at(victim, chunk_size(victim->head))->head |= PIU;
                return result;
            }
            chunk *unsorted = bin_at(m_bins, 0);
            victim = unsorted->fd;
            chunk *fd = victim->fd;
            u64 head = victim->head;
            if (__builtin_expect(fd == unsorted, 1) && __builtin_expect(victim == m_last_remainder, 1)
                && __builtin_expect(chunk_size(head) - 32 >= nb, 1)) {
                u64 size = chunk_size(head);
                u64 rsize = size - nb;
                chunk *rem = chunk_at(victim, nb);
                victim->head = (head & ~SIZE_MASK) | nb;
                fd->fd = fd->bk = rem;
                rem->fd = rem->bk = fd;
                result = &victim->fd;
                rem->head = rsize | m_tag | PIU;
                chunk_at(rem, rsize)->prev_size = rsize;
                m_last_remainder = rem;
                return result;
            }
            idx = sidx;
        } else {
            int log = 63 - __builtin_clzl(nb);
            if (m_pending)
                drain();
            idx = std::min(38, log * 4 - 17 + (int)((nb >> (log - 2)) & 3));
        }
        if (sort_unsorted(nb, &result))
            return result;
        if (nb > 255) {
            chunk *bin = bin_at(m_bins, idx);
            u64 key = nb | m_tag;
            for (chunk *victim = bin->bk; victim != bin; victim = victim->bk) {
                if (key > victim->head)
                    continue;
                u64 head = victim->head;
                u64 size = chunk_size(head);
                u64 rsize = size - nb;
                unlink(victim);
                if (rsize > 31) {
                    chunk *rem = chunk_at(victim, nb);
                    victim->head = (head & ~SIZE_MASK) | nb;
                    chunk *unsorted = bin_at(m_bins, 0);
                    chunk *bk = unsorted->bk;
                    rem->bk = bk;
                    rem->fd = unsorted;
                    rem->head = rsize | m_tag | PIU;
                    chunk_at(rem, rsize)->prev_size = rsize;
                    unsorted->bk = rem;
                    bk->fd = rem;
                } else
                    chunk_at(victim, size)->head |= PIU;
                return &victim->fd;
            }
        }
        if (idx + 1 <= 38 && allocate_from_bins(nb, idx + 1, &result))
            return result;
        if (__builtin_expect(!m_pending, 0))
            return 0;
        drain();
    }
}

void *heap::allocate_aligned(u64 nb, u64 align)
{
    void *mem = allocate(nb + align + 16);
    void *result = 0;
    if (__builtin_expect(mem != 0, 1)) {
        chunk *p = (chunk *)((char *)mem - 16);
        u64 head = p->head;
        u64 size = chunk_size(head);
        if ((u64)mem % align != 0) {
            u64 lead = (((u64)mem + align + 31) & -align) - (u64)mem;
            chunk *q = chunk_at(p, lead);
            size -= lead;
            p->head = (head & PIU) | m_tag | lead;
            chunk *bin = bin_at(m_bins, 0);
            chunk *bk = bin->bk;
            p->fd = bin;
            p->bk = bk;
            bin->bk = p;
            bk->fd = p;
            q->prev_size = lead;
            head = size | m_tag;
            q->head = head;
            p = q;
        }
        u64 rsize = size - nb;
        if (rsize > 31) {
            p->head = (head & ~SIZE_MASK) | nb;
            chunk *rem = chunk_at(p, nb);
            rem->head = rsize | m_tag | PIU;
            release(rem);
        }
        result = &p->fd;
    }
    return result;
}
