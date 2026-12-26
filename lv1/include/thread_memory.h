#ifndef LV1_THREAD_MEMORY_H
#define LV1_THREAD_MEMORY_H

#include "heap.h"
#include "ref.h"
#include "linear_table.h"

class thread_memory {
public:
    heap **m_heaps;
    u64 *m_counts;
    stockpile **m_pools;
    release_pool m_release;

    thread_memory(u64 *status);
    release_pool *release() { return &m_release; }
    stockpile *page_pool(unsigned int cpu);
    void check_leaks();
    heap *heap_of(unsigned int cpu);
};

extern linear_table_detail::table g_thread_memories;

void thread_memory_init();
thread_memory *thread_memory_for(u64 id);

#endif
