#ifndef LV1_IO_ALLOCATER_H
#define LV1_IO_ALLOCATER_H

typedef unsigned long u64;

u64 io_page_size(u64 shift);
#ifdef VALID_IO_PAGE_SHIFT_BOOL
bool valid_io_page_shift(u64 shift);
#else
int valid_io_page_shift(u64 shift);
#endif

void iosys_udelay(long us);
void iosys_delay(long ms);

template <class T> class io_list {
public:
    T *m_head;

#ifdef IO_LIST_UNIT
    static T *with(T *head, T *n)
    {
        T *first = head;
        T *p = first;
        while (!p->precedes(n)) {
            if (p->m_next == 0) {
                T *next = p->m_next;
                p->m_next = n;
                n->m_prev = p;
                n->m_next = next;
                return first;
            }
            p = p->m_next;
        }
        if (p == first)
            first = n;
        T *prev = p->m_prev;
        if (prev != 0)
            prev->m_next = n;
        n->m_prev = prev;
        n->m_next = p;
        p->m_prev = n;
        return first;
    }
#else
    void insert(T *n)
    {
        T *head = m_head;
        if (head == 0) {
            m_head = n;
            return;
        }
        for (T *p = head; ; p = p->m_next) {
            if (p->precedes(n)) {
                if (p == head)
                    head = n;
                T *prev = p->m_prev;
                if (prev != 0)
                    prev->m_next = n;
                n->m_prev = prev;
                n->m_next = p;
                p->m_prev = n;
                break;
            }
            if (p->m_next == 0) {
                p->m_next = n;
                n->m_prev = p;
                n->m_next = p->m_next;
                break;
            }
        }
        m_head = head;
    }
#endif
    void insert_by_key(T *n)
    {
        T *head = m_head;
        if (head == 0) {
            m_head = n;
            return;
        }
        for (T *p = head; ; p = p->m_next) {
            if (p->m_key > n->m_key) {
                if (p == head)
                    head = n;
                T *prev = p->m_prev;
                if (prev != 0)
                    prev->m_next = n;
                n->m_prev = prev;
                n->m_next = p;
                p->m_prev = n;
                break;
            }
            if (p->m_next == 0) {
                p->m_next = n;
                n->m_prev = p;
                n->m_next = p->m_next;
                break;
            }
        }
        m_head = head;
    }
    static void unlink(T *n)
    {
        T *next = n->m_next;
        if (next != 0)
            next->m_prev = n->m_prev;
        T *prev = n->m_prev;
        if (prev != 0)
            prev->m_next = next;
    }
#ifdef IO_LIST_UNIT
    static T *without(T *head, T *n)
    {
        T *first = head;
        for (T *p = first; p != 0; p = p->m_next)
            if (p == n) {
                if (p == first)
                    first = first->m_next;
                unlink(n);
                break;
            }
        return first;
    }
#else
    void remove(T *n)
    {
        T *head = m_head;
        if (n == head) {
            head = head->m_next;
            unlink(n);
        } else {
            for (T *p = head->m_next; p != 0; p = p->m_next)
                if (p == n) {
                    unlink(n);
                    break;
                }
        }
        m_head = head;
    }
#endif
};

template <class T> class io_list_node {
public:
    u64 m_owner;
    u64 m_key;
    T *m_prev;
    T *m_next;

    io_list_node(u64 owner, u64 key) : m_owner(owner), m_key(key), m_prev(0), m_next(0) { }
    virtual ~io_list_node() { }
    virtual bool precedes(T *other) { return false; }
};

class io_allocater {
public:
    class region;
    class chunk;

    u64 m_base;
    u64 m_size;
    io_list<region> m_regions;

    io_allocater(u64 base, u64 size) : m_base(base), m_size(size) { m_regions.m_head = 0; }
    virtual ~io_allocater();
    virtual void segments(u64 lpar, u64 size, u64 shift, u64 *count, u64 *segsize);
    virtual int allocate_segments(u64 lpar, u64 size, u64 shift, u64 *base, u64 *count,
                                  u64 *segsize);
    virtual int release_segments(u64 base, u64 count, u64 segsize);

    int release(u64 lpar, u64 address);
    int allocate(u64 lpar, u64 size, u64 shift, u64 *address);
};

class internal_io_allocater : public io_allocater {
public:
    internal_io_allocater(u64 base, u64 size);
    virtual ~internal_io_allocater();
    virtual void segments(u64 lpar, u64 size, u64 shift, u64 *count, u64 *segsize);
    virtual int allocate_segments(u64 lpar, u64 size, u64 shift, u64 *base, u64 *count,
                                  u64 *segsize);
    virtual int release_segments(u64 base, u64 count, u64 segsize);
};

class external_io_allocater : public io_allocater {
public:
    u64 m_lpar1_base;
    u64 m_lpar1_size;
    u64 m_scale;

    external_io_allocater(u64 base, u64 size, u64 lpar1_base, u64 lpar1_size,
                          u64 scale);
    virtual ~external_io_allocater();
    virtual void segments(u64 lpar, u64 size, u64 shift, u64 *count, u64 *segsize);
    virtual int allocate_segments(u64 lpar, u64 size, u64 shift, u64 *base, u64 *count,
                                  u64 *segsize);
    virtual int release_segments(u64 base, u64 count, u64 segsize);
};

#endif
