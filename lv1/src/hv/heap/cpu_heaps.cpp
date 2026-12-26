#include "heap.h"
#include "cellos_std.h"
#include "unit_static.h"
#include "loader_param.h"
#include "console_devices.h"
#include "ref.h"

heap **g_cpu_heaps;
bool g_per_cpu_heaps;
stockpile *g_page_pool;
auto_release_object **g_release_pool;
void *g_memory_root;
void *g_memory_map;
void *g_memory_regions[2];
static u32 s_boot_memory_released;
static u32 s_device_memory_released;

extern char __boot_start[], __boot_end[];
extern char __static_init_start[], __static_init_end[];
extern char __device_init_start[], __device_init_end[];

int sub_2BF2EC()
{
    return 1;
}

int sub_2BF2F4()
{
    return 1;
}

int sub_2BF2FC()
{
    return 2;
}

void *sub_2BF304(long i)
{
    return g_memory_regions[i];
}

int sub_2BF314()
{
    return 2;
}

unsigned int last_cpu()
{
    return 1;
}

void *sub_2BF324(int i)
{
    if (i != 0)
        return 0;
    return g_memory_root;
}

void *sub_2BF33C(int i)
{
    if (i != 0)
        return 0;
    return g_memory_map;
}

heap *cpu_heap_entry(long i)
{
    return g_cpu_heaps[i];
}

heap *cpu_heap(unsigned int cpu)
{
    if (g_per_cpu_heaps)
        return g_cpu_heaps[cpu];
    return g_cpu_heaps[0];
}

__attribute__((used)) inline stockpile *cpu_page_pool(unsigned int cpu)
{
    return g_page_pool;
}

auto_release_object **cpu_release_pool(unsigned int cpu)
{
    return g_release_pool;
}

void enable_per_cpu_heaps()
{
    g_per_cpu_heaps = true;
}

static inline u32 atomic_swap(u32 *p, u32 v)
{
    u32 old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tstwcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(p), "r"(v) : "cr0", "memory");
    return old;
}

static inline u64 page_up(const char *p)
{
    return ((u64)p + 4095) & ~4095UL;
}

static inline u64 page_down(const char *p)
{
    return (u64)p & ~4095UL;
}

void release_boot_memory()
{
    if (__builtin_expect(atomic_swap(&s_boot_memory_released, 1) != 0, 1))
        return;
    u64 start = page_up(__boot_start);
    u64 end = page_down(__boot_end);
    if (__builtin_expect(start < end, 1)) {
        memset_stub((void *)start, 0, end - start);
        t_page_pool->add_range(start, end);
    }
    start = page_up(__static_init_start);
    end = page_down(__static_init_end);
    if (__builtin_expect(start < end, 1))
        cpu_page_pool(cpu_id())->add_range(start, end);
}

void release_device_init_memory()
{
    if (__builtin_expect(atomic_swap(&s_device_memory_released, 1) != 0, 1))
        return;
    u64 start = page_up(__device_init_start);
    u64 end = page_down(__device_init_end);
    if (__builtin_expect(start < end, 1))
        cpu_page_pool(cpu_id())->add_range(start, end);
}

struct memory_root {
    u64 m_0;
    u64 m_bp_base;
    u32 m_16;
    u32 m_20;
    memory_root(u64 bp) : m_0(0), m_bp_base(bp), m_16(0), m_20(0) {}
};
struct memory_map {
    u32 m_0;
    u32 m_4;
    memory_root *m_root;
    void **m_regions;
    u64 m_area0;
    u64 m_area1;
    u64 m_40;
    memory_map(u64 bp) : m_0(0), m_4(0), m_root((memory_root *)g_memory_root), m_regions(g_memory_regions),
                         m_area0(bp | 0x500000), m_area1(bp | 0x508000), m_40(0) {}
};
struct memory_map_region {
    memory_map *m_map;
    u32 m_index;
    u32 m_id;
    u32 m_irq;
    u64 m_24;
    memory_map_region(u32 i) : m_map((memory_map *)g_memory_map), m_index(i), m_id(i), m_irq(i + 14), m_24(0) {}
};

void spu_configure(memory_root *root);

void memory_map_init()
{
    u64 bp = bp_base(loader_params());
    memory_root *root = new (cpu_allocate(sizeof(memory_root), 0)) memory_root(bp);
    g_memory_root = root;
    if (__builtin_expect(root == 0, 0))
        abend_memory_shortage();
    memory_map *map = new (cpu_allocate(sizeof(memory_map), 0)) memory_map(bp);
    g_memory_map = map;
    if (__builtin_expect(map == 0, 0))
        abend_memory_shortage();
    for (u32 i = 0; i != 2; i++) {
        memory_map_region *r = new (cpu_allocate(sizeof(memory_map_region), 0)) memory_map_region(i);
        g_memory_regions[i] = r;
        if (__builtin_expect(r == 0, 0))
            abend_memory_shortage();
    }
    spu_configure((memory_root *)g_memory_root);
}

extern heap g_boot_heap;
extern buddy_allocator *g_root_buddy;
extern const u64 g_heap_min_chunk;
extern char __bss_end[];
extern char g_tls_data_end[];

static inline u64 chunk_size(u64 n)
{
    return std::max((n + 23) & ~15UL, g_heap_min_chunk);
}

static inline void *boot_new(heap *h, u64 size)
{
    void *p = h->allocate(size);
    if (h->m_fill != 0 && p != 0) {
        u64 *q = (u64 *)p;
        for (u64 k = size / 8 - 1; k != 0; k--)
            *q++ = h->m_fill;
    }
    if (p == 0)
        abend_memory_shortage();
    return p;
}

void heaps_init()
{
    heap *h = new (&g_boot_heap) heap;
    loader_param_table *t = loader_params();
    u64 mem = memory_size(t);
    int order = 64 - __builtin_clzl(mem - 1);
    u64 big = buddy_allocator::metadata_size(order, 18, order);
    u64 small = buddy_allocator::metadata_size(order, 12, 18);
    u64 end = (big + small + (u64)__bss_end + 0x10000 + 4095) & ~4095UL;
    end = std::min(end, mem);
    h->add_pages(__bss_end, end - (u64)__bss_end, 0, 0);

    buddy_allocator::list *lists = (buddy_allocator::list *)boot_new(h, chunk_size(big));
    g_root_buddy = new (boot_new(h, 64)) buddy_allocator(0, lists, order, 18, order);
    budget *b = (budget *)boot_new(h, chunk_size(sizeof(budget)));
    b->residual = 0;
    b->used = mem;
    buddy_allocator::list *lists2 = (buddy_allocator::list *)boot_new(h, chunk_size(small));
    stockpile *pool = new (boot_new(h, 80)) stockpile(g_root_buddy, b, lists2);
    g_page_pool = pool;

    u64 lv0 = 0, lv0_size = 0;
    if ((bool)loader_param_get(t, "sys.lv0.address", &lv0)
        && (bool)loader_param_get(t, "sys.lv0.size", &lv0_size)) {
        g_page_pool->add_range(lv0 + lv0_size, 0x200000);
    } else {
        u64 version = 0, revision = 0;
        if ((bool)loader_param_get(t, "sys.lv0.version", &version)
            && (bool)loader_param_get(t, "sys.lv0.revision", &revision)) {
            u64 text[1] = { revision };
            u64 rev = 0;
            for (int i = 0; i < 8; i++) {
                u8 c = ((u8 *)text)[i];
                if (c == 0)
                    break;
                rev = rev * 10 + c - '0';
            }
            if (version > 0x302E382E32000000UL || (version == 0x302E382E32000000UL && rev > 329))
                g_page_pool->add_range(0x180000, 0x200000);
        }
    }
    g_page_pool->add_range(page_up(g_tls_data_end), 0x10000);
    g_page_pool->add_range(end, mem);

    heap **heaps = (heap **)boot_new(h, chunk_size(16));
    g_cpu_heaps = heaps;
    heaps[0] = h;
    heaps[1] = new (boot_new(h, 1008)) heap;
    release_pool *rp = new (boot_new(h, g_heap_min_chunk)) release_pool;
    g_release_pool = (auto_release_object **)rp;
}
