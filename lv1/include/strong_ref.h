#ifndef LV1_STRONG_REF_H
#define LV1_STRONG_REF_H

#include "ref.h"

template <class T> class strong_ref {
public:
    T *m_ptr;

    strong_ref(T *p = 0) : m_ptr(0)
    {
        if (p != 0)
            p->add_ref();
        swap_pointer(&m_ptr, p);
    }
    strong_ref(const strong_ref &r) : m_ptr(0)
    {
        T *p = r.m_ptr;
        if (p != 0)
            p->add_ref();
        swap_pointer(&m_ptr, p);
    }
    ~strong_ref()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }

    strong_ref &operator=(T *p)
    {
        T *old = swap_pointer(&m_ptr, p);
        if (p != 0)
            p->add_ref();
        if (old != 0)
            old->release();
        return *this;
    }
    strong_ref &operator=(const strong_ref &r) { return *this = r.m_ptr; }

    T *operator->() const { return m_ptr; }
    T *get() const { return m_ptr; }
    operator T *() const { return m_ptr; }
};

#endif
