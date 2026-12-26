#ifndef LV1_MEMORY_SEGMENT_H
#define LV1_MEMORY_SEGMENT_H

#include "memory_region.h"
#include "cellos_std.h"
#include "heap.h"
#ifdef MEMORY_SEGMENT_UNIT
#include "strong_ref.h"
#define MEMORY_SEGMENT_PTR(r) ((r).m_ptr)
#else
#define MEMORY_SEGMENT_PTR(r) (r)
#endif

extern char g_memory_segment_kind[];

class page_store : public auto_release_object {
public:
    u64 m_size;
    int m_shift;
    stockpile *m_pool;
    atomic_pointer<void *> m_pages;

    page_store(u64 *status, u64 size, int shift, stockpile *pool)
        : m_size(size), m_shift(shift), m_pool(pool)
    {
        if (*status == 0) {
            u64 n = (size >> shift) * sizeof(void *);
            void **pages = (void **)std::malloc(n);
            if (pages != 0) {
                memset_stub(pages, 0, n);
                m_pages = pages;
            } else
                *status = 1;
        }
    }
    virtual ~page_store();

    u64 real(u64 offset) const
    {
        return (offset & ((1UL << m_shift) - 1)) + (u64)m_pages.get()[offset >> m_shift];
    }
};

class memory_segment : public memory_region {
public:
    partition_callback_node *m_node;
#ifdef MEMORY_SEGMENT_UNIT
    strong_ref<page_store> m_store;
    strong_ref<lpar> m_lpar;
#else
    page_store *m_store;
    lpar *m_lpar;
#endif
    long m_users;

    memory_segment(u64 *status, lpar *p, page_store *store, u64 size, int shift, u64 flags);
    ~memory_segment();
    bool accessible(lpar *p);
    u64 query(lpar *p, u64 address, int access, bool write, u64 *real);
    u32 rights(lpar *p, u64 offset);
    u64 real_address(lpar *p, u64 address, u64 *real);

    void add_user();
    void remove_user();
    u64 unmap();
    void on_partition_event(lpar *p, int event);

    void drop()
    {
        page_store *s = swap_pointer(&MEMORY_SEGMENT_PTR(m_store), (page_store *)0);
        if (s != 0)
            s->release();
        lpar *p = m_lpar;
        if (p != 0) {
            if (m_node != 0)
                p->m_callbacks.remove(m_node);
            m_node = 0;
        }
        p = swap_pointer(&MEMORY_SEGMENT_PTR(m_lpar), (lpar *)0);
        if (p != 0)
            ((auto_release_object *)p)->release();
    }
};

#endif
