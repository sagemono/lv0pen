#include "cellos_core.h"

void slb_init();
void vdid_table_init();
u64 core_page_size();
void lv1_panic(const char *msg) __attribute__((noreturn));

class PagePool {
public:
    u64 allocateContiguousPages(u32 npages, u64 align, core_status *st);
};
extern PagePool *g_page_pool;

extern u64 g_exception_stack;

class MMU {
public:
    static void initialize();
};

void MMU::initialize()
{
    slb_init();
    vdid_table_init();
    u64 npages = (core_page_size() + 8191) / core_page_size();
    core_status st(0, 0);
    u64 p = g_page_pool->allocateContiguousPages(npages, 1, &st);
    if (p == ~0UL)
        lv1_panic("MMU::initialize(): resource shortage\n");
    *(u64 *)(p + 8176) = 0;
    *(u64 *)(p + 8064) = p + 8176;
    g_exception_stack = p + 8064;
}
