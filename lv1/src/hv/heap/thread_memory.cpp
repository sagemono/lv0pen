#include "thread_memory.h"
#include "cellos_std.h"
#include "console.h"
#include "cpu.h"

int sub_2BF2EC();
int sub_2BF314();

release_pool *thread_memory_release(thread_memory *m)
{
    return m->release();
}

stockpile *thread_memory::page_pool(unsigned int cpu)
{
    return cpu_page_pool(cpu);
}

thread_memory::thread_memory(u64 *status) : m_heaps(0), m_counts(0), m_pools(0)
{
    unsigned int cpus = sub_2BF314();
    unsigned int nodes = sub_2BF2EC();
    m_heaps = (heap **)std::malloc(sizeof(heap *) * cpus);
    m_pools = (stockpile **)std::malloc(sizeof(stockpile *) * nodes);
    m_counts = (u64 *)std::malloc(sizeof(u64) * nodes);
    if (__builtin_expect(m_heaps != 0, 1))
        memset_stub(m_heaps, 0, sizeof(heap *) * cpus);
    if (__builtin_expect(m_pools != 0, 1))
        memset_stub(m_pools, 0, sizeof(stockpile *) * nodes);
    if (__builtin_expect(m_counts != 0, 1))
        memset_stub(m_counts, 0, sizeof(u64) * nodes);
    if (__builtin_expect(m_heaps == 0, 0) || __builtin_expect(m_pools == 0, 0)
        || __builtin_expect(m_counts == 0, 0)) {
        if (*status == 0)
            *status = 1;
    }
}

void thread_memory::check_leaks()
{
    unsigned int cpus = sub_2BF314();
    u64 n = sub_2BF2EC();
    int nodes = n;
    if (__builtin_expect(m_heaps != 0, 1)) {
        for (unsigned int i = 0; i != cpus; i++) {
            heap *h = m_heaps[i];
            if (__builtin_expect(h == 0, 0))
                continue;
            u64 st[2];
            h->drain();
            h->statistics(st);
            if (st[0] == 0)
                continue;
            console_puts("memory leak in heap for thread #");
            put_number(i, 10, 0);
            console_puts(" is detected.\n  managed memory: ");
            put_number(st[0], 10, 0);
            console_puts("\n  leak: ");
            put_number(st[0] - st[1], 10, 0);
            console_puts("\n");
            h->dump();
        }
    }
    if (__builtin_expect(m_pools != 0, 1)) {
        for (unsigned int i = 0; i != nodes; i++) {
            stockpile *p = m_pools[i];
            if (__builtin_expect(p == 0, 0) || p->m_budget->used == 0)
                continue;
            console_puts("memory leak in stockpile for node #");
            put_number(i, 10, 0);
            console_puts(" is detected.\n");
            p->dump();
        }
    }
}

void thread_memory_init()
{
    u64 status = 0;
    int bits = real_address_bits();
    new (&g_thread_memories) linear_table_detail::table(&status, 8, 6, std::max(6, bits));
    if (status != 0)
        abend("memory shortage");
}

heap *thread_memory::heap_of(unsigned int cpu)
{
    heap **heaps = m_heaps;
    heap *h = 0;
    if (__builtin_expect(heaps != 0, 1)) {
        h = heaps[cpu];
        if (__builtin_expect(h == 0, 0)) {
            h = (heap *)allocate_from(cpu_heap(cpu), cpu_page_pool(cpu), cpu_release_pool(cpu),
                                      sizeof(heap), 0);
            if (h != 0)
                new (h) heap();
            heaps[cpu] = h;
        }
    }
    return h;
}

thread_memory *thread_memory_for(u64 id)
{
    linear_table_detail::table *t = &g_thread_memories;
    if (!t->is_available(id))
        return (thread_memory *)t->at(id);
    if (t->reserve(id) != 0)
        return 0;
    new (&t->at(id)) atomic_pointer<thread_memory>();
    u64 status = 0;
    thread_memory *m = new (std::nothrow) thread_memory(&status);
    if (m != 0)
        t->at(id) = m;
    else
        t->deallocate(id);
    return m;
}
