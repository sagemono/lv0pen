#include "cellos_core.h"

u64 page_real_address(u64 size, u64 align);
u64 page_alloc(int order);
void page_free(u64 addr, int order);

class PagePool {
public:
    PagePool(u32 module) : m_module(module) { }
    virtual ~PagePool();
    static u64 realAddress(u64 size, u64 align);
    u32 freePages(u64 addr, u32 npages);
    u64 allocatePage(core_status *st);
    u64 allocateContiguousPages(u32 npages, u64 align, core_status *st);

    u32 m_module;
};

static inline int order_of(u32 n)
{
    return 32 - __builtin_clz(n - 1);
}

static inline int page_order()
{
    long n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"((u64)4095));
    return 64 - n;
}

PagePool::~PagePool()
{
}

u64 PagePool::realAddress(u64 size, u64 align)
{
    u64 ra = page_real_address(size, align);
    u64 r = ~0UL;
    if (ra != 0)
        r = ra;
    return r;
}

u32 PagePool::freePages(u64 addr, u32 npages)
{
    page_free(addr, order_of(npages << 12));
    return 0;
}

u64 PagePool::allocatePage(core_status *st)
{
    u64 p = page_alloc(page_order());
    long r;
    if (p == 0) {
        st->set_code(6);
        r = -1;
    } else
        r = p;
    return r;
}

u64 PagePool::allocateContiguousPages(u32 npages, u64 align, core_status *st)
{
    if (align == 0 || npages == 0) {
        CORE_MISUSE(m_module | 0x409,
                    "PagePool::allocateContiguousPages: The specified alignment or numberOfPages is zero.");
    } else if (__builtin_expect((align & -align) != align, 1)) {
        CORE_MISUSE(m_module | 0x1A09,
                    "PagePool::allocateContiguousPages: The specified alignment is not power of two.");
    } else {
        u64 p = page_alloc(order_of(npages << 12));
        if (p != 0)
            return p;
        st->set_code(6);
        return ~0UL;
    }
    st->set_code(17);
    return ~0UL;
}

static u64 g_core_page_pool[2];

PagePool *page_pool_init(u64 base, u32 size)
{
    return new (g_core_page_pool) PagePool(384 << 16);
}
