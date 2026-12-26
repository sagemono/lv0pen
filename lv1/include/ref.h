#ifndef LV1_REF_H
#define LV1_REF_H

#include "spin_lock.h"

struct list_link {
    list_link *next;
    list_link *prev;
};

class auto_release_object;

struct weak_ref : list_link {
    auto_release_object *owner;
};

class auto_release_object {
public:
    auto_release_object();
    auto_release_object(auto_release_object **pool);
    virtual ~auto_release_object() = 0;

    void add_ref();
    void release();
    void attach(weak_ref *w);
    void detach(weak_ref *w);

    u32 m_count;
    spin_lock m_lock;
    list_link m_weak;
    long m_released;
    auto_release_object *m_next;
};

struct release_pool {
    auto_release_object *m_head;
    release_pool *m_next;

    release_pool();
};

struct release_epoch {
    long m_state;
    long m_entered;
    long m_oldest;
    release_epoch *m_next;

    release_epoch();
};

extern release_epoch *g_release_epochs;
extern release_pool *g_release_pools;

extern __thread auto_release_object **t_release_pool;

long reclaim(auto_release_object **pool, long before);
long reclaim_pool(auto_release_object **pool);
long reclaim_all();

template <class P> static inline P *swap_pointer(P **p, P *v)
{
    P *old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tstdcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(p), "r"(v) : "cr0", "memory");
    return old;
}

template <class T> class atomic_pointer {
public:
    T *m_ptr;

    atomic_pointer() : m_ptr(0) { }
    atomic_pointer &operator=(T *p)
    {
        swap_pointer(&m_ptr, p);
        return *this;
    }
    operator T *() const { return m_ptr; }
    T *get() const { return m_ptr; }
};

template <class T> class ref {
public:
    T *m_ptr;

    ref() : m_ptr(0) { }
    ref(T *p) : m_ptr(0)
    {
        swap_pointer(&m_ptr, p);
        if (p != 0)
            p->add_ref();
    }
    ~ref()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }

    ref &operator=(T *p)
    {
        T *old = swap_pointer(&m_ptr, p);
        if (p != 0)
            p->add_ref();
        if (old != 0)
            old->release();
        return *this;
    }

    T *operator->() const { return m_ptr; }
    T *get() const { return m_ptr; }
};

#endif
