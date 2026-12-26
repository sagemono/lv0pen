#include "heap.h"
#include "ref.h"
#include "cellos_std.h"
#include "console.h"
#include "loader_param.h"
#include "unit_static.h"
#include "io_irq.h"

static const u64 min_block = 32;
static const int min_order = 14;

template <class T> static inline const T &max(const T &a, const T &b)
{
    return a < b ? b : a;
}

static inline u64 block_size(u64 n)
{
    return max(min_block, (n + 8 + 15) & ~15UL);
}

static inline void fill(void *p, u64 size, u64 pattern)
{
    u64 *q = (u64 *)p;
    for (u64 n = size / 8; --n != 0; )
        *q++ = pattern;
}

static inline void *finish(heap *h, void *p, u64 size, u64 n, u64 align)
{
    if (__builtin_expect(h->m_fill != 0, 0)) {
        if (__builtin_expect(p == 0, 0))
            return allocation_failed(n, align);
        fill(p, size, h->m_fill);
    } else if (__builtin_expect(p == 0, 0))
        return allocation_failed(n, align);
    return p;
}

static inline void *allocate(u64 n, u64 align)
{
    heap *h = t_heap;
    if (__builtin_expect(align <= 16, 0)) {
        u64 size = block_size(n);
        void *p = h->allocate(size);
        return finish(h, p, size, n, align);
    }
    u64 size = block_size(n);
    void *p = h->allocate_aligned(size, align);
    return finish(h, p, size, n, align);
}

__thread release_epoch *t_release_epoch;

void set_thread_allocator(heap *h, stockpile *pool, auto_release_object **release)
{
    t_heap = h;
    t_page_pool = pool;
    t_release_pool = release;
    t_release_epoch = cpu_release_epoch(cpu_id());
}

void free_page_range(stockpile *pool, u64 start, u64 end)
{
    pool->add_range(start, end);
}

void free_pages(stockpile *pool, u64 address, int order)
{
    pool->add_region(address, order);
}

static inline long order_of(u64 size)
{
    long zeros;
    __asm__("cntlzd %0,%1" : "=r"(zeros) : "r"(size));
    return 63 - zeros;
}

static void give_back_pages(void *pages, u64 size, stockpile *pool)
{
    pool->add_region((u64)pages, order_of(size));
}

void heap_free(void *p)
{
    t_heap->free(p);
}

void print_memory_usage()
{
    console_puts("Total memory: ");
    u64 total = 0;
    loader_param_get(loader_params(), "mu.1.size", &total);
    put_number(total, 10, 0);
    u64 lv0_address = 0;
    u64 lv0_size = 0;
    loader_param_get(loader_params(), "sys.lv0.address", &lv0_address);
    loader_param_get(loader_params(), "sys.lv0.size", &lv0_size);
    console_puts("\nLv-0 size: ");
    put_number(lv0_address + lv0_size, 10, 0);
    console_puts("\nHeap consumption (Peak): ");
    put_number(g_heap_peak, 10, 0);
    console_puts("\nPeak at: ");
    put_number(g_heap_peak_at, 10, 0);
    console_puts("\n");
}

void out_of_memory(stockpile *pool, int order)
{
    console_puts("WARNING: out of memory - ");
    g_console.set_base(10);
    put_long(pool->m_budget->used + pool->m_budget->residual);
    console_puts("/");
    put_long(pool->m_budget->residual + pool->m_buffer.free_bytes());
    console_puts("/");
    put_long(1UL << order);
    console_puts("\n");
    print_cpu_state();
    if (g_reserved_size == 0) {
        console_puts("FATAL: no reserved memory...\n");
        return;
    }
    pool->add_region(g_reserved_address, 14);
    g_reserved_address += 0x4000;
    g_reserved_size -= 0x4000;
    console_puts("remaining reserved memory = ");
    g_console.set_base(10);
    put_long(g_reserved_size);
    console_puts("\n");
}

void *allocate_pages(stockpile *pool, unsigned int order)
{
    void *p = pool->allocate(order);
    if (__builtin_expect(p == 0, 0)) {
        reclaim_all();
        p = pool->allocate(order);
        if (__builtin_expect(p == 0, 0)) {
            out_of_memory(pool, order);
            p = pool->allocate(order);
            if (__builtin_expect(p == 0, 0))
                return p;
        }
    }
    memset_stub(p, 0, 1UL << order);
    return p;
}

void operator delete(void *p)
{
    t_heap->free(p);
}

void std::free(void *p)
{
    t_heap->free(p);
}

static inline void *try_allocate(heap *h, u64 n)
{
    u64 size = block_size(n);
    void *p = h->allocate(size);
    if (__builtin_expect(h->m_fill != 0, 0)) {
        if (__builtin_expect(p == 0, 0))
            return p;
        fill(p, size, h->m_fill);
    }
    return p;
}

static inline void *try_allocate(heap *h, u64 n, u64 align)
{
    u64 size = block_size(n);
    void *p = h->allocate_aligned(size, align);
    if (__builtin_expect(h->m_fill != 0, 0)) {
        if (__builtin_expect(p == 0, 0))
            return p;
        fill(p, size, h->m_fill);
    }
    return p;
}

static inline void *try_allocate_aligned(u64 n, u64 align)
{
    heap *h = t_heap;
    if (__builtin_expect(align > 16, 1))
        return try_allocate(h, n, align);
    return try_allocate(h, n);
}

static inline void *try_allocate_any(u64 n, u64 align)
{
    if (align == 0)
        return try_allocate(t_heap, n);
    return try_allocate_aligned(n, align);
}

void *allocation_failed(u64 n, u64 align)
{
    reclaim_pool(t_release_pool);
    void *p = try_allocate_any(n, align);
    if (__builtin_expect(p != 0, 0))
        return p;
    int bits = 64 - __builtin_clzl(n + 71 + align);
    int order = max(min_order, bits);
    void *pages = t_page_pool->allocate(order);
    if (__builtin_expect(pages == 0, 0)) {
        reclaim_all();
        pages = t_page_pool->allocate(order);
        if (__builtin_expect(pages == 0, 0)) {
            out_of_memory(t_page_pool, order);
            pages = t_page_pool->allocate(order);
            if (__builtin_expect(pages == 0, 0))
                return 0;
        }
    }
    t_heap->add_pages(pages, 1UL << order, give_back_pages, t_page_pool);
    return try_allocate_any(n, align);
}

int posix_memalign(void **out, u64 align, u64 size)
{
    if (align == 0 || (align & -align) != align)
        return -1;
    void *p = allocate(size, align);
    if (p == 0)
        return -1;
    *out = p;
    return 0;
}

void *operator new(unsigned long size, const std::nothrow_t &) throw()
{
    return allocate(size, 0);
}

static inline void *try_allocate_from(heap *h, u64 n, u64 align, bool small)
{
    if (align == 0)
        return try_allocate(h, n);
    if (small)
        return try_allocate(h, n);
    return try_allocate(h, n, align);
}

static inline void *allocation_failed_from(heap *h, stockpile *pool, auto_release_object **release,
                                           u64 n, u64 align, bool small)
{
    reclaim_pool(release);
    void *p = try_allocate_from(h, n, align, small);
    if (!__builtin_expect(p == 0, 0))
        return p;
    int bits = 64 - __builtin_clzl(n + 71 + align);
    int order = max(min_order, bits);
    void *pages = pool->allocate(order);
    if (__builtin_expect(pages == 0, 0)) {
        reclaim_all();
        pages = pool->allocate(order);
        if (__builtin_expect(pages == 0, 0)) {
            out_of_memory(pool, order);
            pages = pool->allocate(order);
            if (__builtin_expect(pages == 0, 0))
                return 0;
        }
    }
    h->add_pages(pages, 1UL << order, give_back_pages, pool);
    return try_allocate_from(h, n, align, small);
}

void *allocate_from(heap *h, stockpile *pool, auto_release_object **release, u64 n, u64 align)
{
    bool small = align <= 16;
    void *p;
    if (small)
        p = try_allocate(h, n);
    else
        p = try_allocate(h, n, align);
    if (__builtin_expect(p == 0, 0))
        return allocation_failed_from(h, pool, release, n, align, small);
    return p;
}

void *cpu_allocate(u64 n, u64 align)
{
    return allocate_from(cpu_heap(cpu_id()), cpu_page_pool(cpu_id()), cpu_release_pool(cpu_id()), n, align);
}

void *memalign(u64 size, u64 align)
{
    return allocate(size, align);
}

class shutdown_callback {
public:
    virtual ~shutdown_callback() { }
    virtual void invoke(u32 reason) = 0;
};
class shutdown_function : public shutdown_callback {
public:
    void (*m_fn)();

    shutdown_function(void (*fn)()) : m_fn(fn) { }
    void invoke(u32) { m_fn(); }
};
typedef callback_node<shutdown_callback> shutdown_callback_node;
extern lf_list g_shutdown_callbacks;

static u64 s_ahcr;
static volatile u32 s_ahcr_state;

static inline u32 ahcr_compare_and_swap(volatile u32 *p, u32 expected, u32 v)
{
    u32 old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
    return old;
}

static inline bool ahcr()
{
    if (__builtin_expect(s_ahcr_state != 2, 0)) {
        u32 old = ahcr_compare_and_swap(&s_ahcr_state, 0, 1);
        switch (old) {
        case 0:
            loader_param_get(loader_params(), "sys.lv1.ahcr", &s_ahcr);
            __asm__ volatile("lwsync" ::: "memory");
            s_ahcr_state = 2;
            break;
        case 1:
            __asm__ volatile("mr 1,1");
            while (s_ahcr_state != 2)
                ;
            __asm__ volatile("mr 2,2");
            break;
        }
    }
    return s_ahcr != 0;
}

void register_memory_usage_report()
{
    if (ahcr())
        ::new (allocate(sizeof(shutdown_callback_node) + sizeof(shutdown_function), 0))
            shutdown_callback_node(&g_shutdown_callbacks, (shutdown_function *)0, print_memory_usage);
}

void *std::malloc(unsigned long n)
{
    return allocate(n, 0);
}
