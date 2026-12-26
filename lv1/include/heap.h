#ifndef LV1_HEAP_H
#define LV1_HEAP_H

typedef unsigned long u64;
typedef unsigned int u32;

#include "spin_lock.h"

class stockpile;

class heap {
public:
    typedef void (*give_back_fn)(void *, u64, stockpile *);

    struct chunk {
        u64 prev_size;
        u64 head;
        chunk *fd;
        chunk *bk;
    };
    struct segment : chunk {
        chunk *base;
        u64 size;
        stockpile *pool;
        give_back_fn give_back;
    };

    static const u64 PIU = 1;
    static const u64 LAST = 2;
    static const u64 SIZE_MASK = 0x03FFFFFFFFFFFFF0UL;
    static const u64 TAG_MASK = 0xFC00000000000000UL;
    static const int NQUEUES = 17;
    static const int NCACHES = 16;
    static const int NBINS = 39;

    u64 m_fill;
    u64 m_free_fill;
    chunk *m_queue[NQUEUES];
    chunk *m_cache[NCACHES];
    chunk *m_bins[NBINS * 2];
    u64 m_tag;
    chunk *m_last_remainder;
    segment m_segments;
    u64 m_binmap[1];
    bool m_pending;

    heap();
    void *allocate(u64 size);
    void *allocate_aligned(u64 size, u64 align);
    void free(void *p);
    void add_pages(void *pages, u64 size, give_back_fn give_back, stockpile *pool);
    void dump();
    void statistics(u64 *out);
    inline void drain();

private:
    void print_head(u64 head);
    bool allocate_from_bins(u64 nb, int idx, void **out);
    bool sort_unsorted(u64 nb, void **out);
    inline void release(chunk *p);
};

struct budget {
    u64 used;
    u64 residual;

    static void add(u64 *p, u64 d)
    {
        u64 old, sum;
        __asm__ volatile("1: ldarx %0,0,%2\n\tadd %1,%0,%3\n\tstdcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(sum) : "r"(p), "r"(d) : "cr0", "memory");
    }
    static bool subtract(u64 *p, u64 n)
    {
        u64 v;
        bool done;
        __asm__ volatile("li %1,0\n1:\tldarx %0,0,%2\n\tcmpld %0,%3\n\tblt- 2f\n\tsubf %0,%3,%0\n\t"
                         "stdcx. %0,0,%2\n\tbne- 1b\n\tli %1,1\n2:"
                         : "=&r"(v), "=&r"(done) : "b"(p), "r"(n) : "cr0", "memory");
        return done;
    }
    bool take(u64 n)
    {
        bool taken = false;
        if (subtract(&residual, n)) {
            add(&used, n);
            taken = true;
        }
        return taken;
    }
    void give_back(u64 n)
    {
        add(&residual, n);
        add(&used, -n);
    }
};

class buddy_allocator {
public:
    spin_lock m_lock;
    char *m_base;
    struct list {
        list *next;
        list *prev;
    } *m_free;
    u64 *m_bitmap;
    int m_size_order;
    int m_min_order;
    int m_max_order;

    buddy_allocator(char *base, list *lists, int size_order, int min_order, int max_order);
    static u64 metadata_size(int size_order, int min_order, int max_order);
    u64 free_bytes();
    void dump();
    void free(u64 address, int order);
    void *allocate(int order);
    void *allocate_at(u64 address, int order);
    void add_range(u64 start, u64 end);

private:
    bool is_free(u64 address, int order);
    void insert(u64 address, int order);
    void remove(u64 address, int order);
    void insert_range(u64 start, u64 end);
    void *take(int level, int order);
};

class stockpile {
public:
    buddy_allocator *m_parent;
    buddy_allocator m_buffer;
    budget *m_budget;

    static const int chunk_order = 18;

    stockpile(buddy_allocator *parent, budget *b, buddy_allocator::list *lists);
    void dump();
    void add_region(u64 address, int order);
    void *allocate(int order);
    void add_range(u64 start, u64 end);
};

class auto_release_object;
struct release_epoch;

static inline unsigned int cpu_id()
{
    u64 pir;
    __asm__ volatile("mfspr %0,1023" : "=r"(pir));
    return pir;
}

void check_allocation_size(u64 size, u64 order, int heap);

heap *cpu_heap(unsigned int cpu);
stockpile *cpu_page_pool(unsigned int cpu);
auto_release_object **cpu_release_pool(unsigned int cpu);
release_epoch *cpu_release_epoch(unsigned int cpu);
#ifdef LV1_MAIN_UNIT
void *sub_2BF304(unsigned int i);
#else
void *sub_2BF304(long i);
#endif

extern u64 g_heap_peak;
extern u32 g_heap_peak_at;
extern u64 g_reserved_size;
extern u64 g_reserved_address;

extern __thread heap *t_heap;
extern __thread stockpile *t_page_pool;
extern __thread release_epoch *t_release_epoch;

void set_thread_allocator(heap *h, stockpile *pool, auto_release_object **release);
void free_page_range(stockpile *pool, u64 start, u64 end);
void free_pages(stockpile *pool, u64 address, int order);
void heap_free(void *p);

void print_memory_usage();
void out_of_memory(stockpile *pool, int order);
void *allocate_pages(stockpile *pool, int order);
void *allocation_failed(u64 size, u64 align);
int posix_memalign(void **out, u64 align, u64 size);
void *allocate_from(heap *h, stockpile *pool, auto_release_object **release,
                    u64 n, u64 align);
void *cpu_allocate(u64 n, u64 align);
void *memalign(u64 size, u64 align);

#endif
