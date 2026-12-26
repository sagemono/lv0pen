#ifndef LV1_MEMORY_REGION_H
#define LV1_MEMORY_REGION_H

#include "so_hash.h"
#include "lpar.h"
#include "addr_pair.h"
#ifdef MEMORY_REGION_UNIT
#include "strong_ref.h"
#endif

struct addr_entry {
    u64 m_key;
    ref<auto_release_object> m_value;
};

class addr_node : public so_node {
public:
    addr_entry m_entry;

    ~addr_node() { }
};

class addr_map : public so_hash {
public:
    u64 m_reserved;

    ~addr_map() { }
    long remove(u64 *key);
    addr_entry *find(u64 *key);
    int insert(u64 *key, ref<auto_release_object> *value);
};

class memory_region;

class segment_map {
public:
    lpar *m_lpar;
    u64 m_next;
    addr_map m_map;
    lf_node *m_node;

    segment_map(u64 *status, lpar *p);
    ~segment_map();
    memory_region *get(u64 key, bool raw);
    memory_region *get_containing(u64 address, bool raw);
    void set(u64 key, auto_release_object *o);
    void remove(u64 key);
    u64 allocate(u64 *status, u64 size, u64, u64, bool fixed);
    void on_partition(lpar *p, int event);
    void clear(u64 key);
};

#ifndef MEMORY_REGION_OWN_SEGMENTS_OF
static inline segment_map *segments_of(lpar *p)
{
    u64 a, b;
    ADDR_PAIR(a, b, sym_600f20, sym_600540);
    return (segment_map *)((u64)p->m_data + a - b);
}
#endif

class release_list {
public:
    u64 m_head;

    release_list() : m_head(0) { }
    ~release_list()
    {
        lf_node *n = (lf_node *)(m_head & ~1UL);
        while (n != 0) {
            n->release();
            n = (lf_node *)(n->m_next & ~1UL);
        }
    }
};

class region_callback {
public:
    virtual ~region_callback() { }
    virtual void invoke(memory_region *r) = 0;
};
typedef callback_node<region_callback> region_callback_node;

template <class T> class region_method : public region_callback {
public:
    T *m_obj;
    void (T::*m_fn)(memory_region *);

    region_method(T *obj, void (T::*fn)(memory_region *)) : m_obj(obj), m_fn(fn) { }
    void invoke(memory_region *r) { (m_obj->*m_fn)(r); }
};

class region_guard;

#ifdef MEMORY_REGION_UNIT
class typed_object : public auto_release_object {
public:
    u64 m_class;

    typed_object(u64 c) : m_class(c) { }
    virtual ~typed_object();
};

class memory_region : public typed_object {
public:
#else
class memory_region : public auto_release_object {
public:
    char *m_class;
#endif
    spin_lock m_lock;
#ifdef MEMORY_REGION_UNIT
    strong_ref<lpar> m_owner;
    u64 m_class_name;
#else
    ref<lpar> m_owner;
    char *m_class_name;
#endif
    u64 m_key;
    u64 m_size;
    u64 m_flags;
    long m_end;
    long m_done;
    long m_changes;
    release_list m_pending;
    u64 m_r88;
    lf_list m_listeners;
    lf_node *m_node;
    int m_page_shift;
    bool m_dying;

    memory_region(u64 *status, lpar *owner, char *class_name, u64 key, u64 size,
                  int page_shift, u64 flags);
    virtual ~memory_region();
    virtual bool accessible(lpar *p) = 0;
    virtual u64 query(lpar *p, u64 offset, int page_shift, bool write, u64 *real) = 0;
    virtual u32 rights(lpar *p, u64 offset) = 0;
    virtual u64 real_address(lpar *p, u64 offset, u64 *real) = 0;
    virtual void started();
    virtual void stopped();

    void settle(long target);
    void on_partition(lpar *p, int event);
#ifdef MEMORY_REGION_UNIT
    long destroy(region_guard *held);
#else
    int destroy(region_guard *held);
#endif
    long release_by(region_guard *held);
};

class region_guard {
public:
    memory_region *m_region;
    spin_lock::lock m_lock;

    region_guard(memory_region *r) : m_region(r), m_lock(&r->m_lock) { }
    void release() { m_lock.release(); }
    void acquire() { m_lock.acquire(); }
};

long query_region(int raw, lpar *p, u64 address, u64 *base, u64 *size, u64 *translated,
                  u64 *page_shift, u64 *flags);
long query_region_of(u64 lpar_id, u64 address, u64 *base, u64 *size, u64 *translated,
                     u64 *page_shift, u64 *flags);

#endif
