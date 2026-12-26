#ifndef LV1_LPAR_H
#include "io_irq.h"
#endif
#ifndef LV1_LPAR_H
#define LV1_LPAR_H

#include "address_space.h"
#include "linear_table.h"

template <class T> class counted {
public:
    T *m_ptr;

    counted(T *p) : m_ptr(p)
    {
        if (p != 0)
            p->add_ref();
    }
    ~counted()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
    T *operator->() const { return m_ptr; }
    T *get() const { return m_ptr; }
};

class table_entry {
public:
    atomic_pointer<linear_table_detail::table> m_table;
    u64 m_id;

    table_entry(u64 *status, linear_table_detail::table *t, u64 id) : m_id(0)
    {
        u64 rc;
        if (id != 0) {
            rc = t->reserve(id);
            if (rc == 0) {
                ref<auto_release_object> none;
                new (&t->at(id)) ref<auto_release_object>(none.get());
                m_id = id;
            }
        } else {
            rc = t->allocate(&m_id);
            if (rc == 0) {
                ref<auto_release_object> none;
                new (&t->at(m_id)) ref<auto_release_object>(none.get());
            }
        }
        if (rc == 0)
            m_table = t;
        if (*status == 0)
            *status = rc;
    }
    ~table_entry()
    {
        linear_table_detail::table *t = m_table;
        if (t != 0) {
#ifdef LPAR_UNIT
            u64 id = m_id;
            auto_release_object *o = (auto_release_object *)t->at(id);
            if (o != 0)
                o->release();
            t->deallocate(id);
#else
            auto_release_object *o = (auto_release_object *)t->at(m_id);
            if (o != 0)
                o->release();
            t->deallocate(m_id);
#endif
            m_table = 0;
        }
    }
    void publish(auto_release_object *o)
    {
        void *&slot = m_table.get()->at(m_id);
        o->add_ref();
        auto_release_object *old = swap_pointer((auto_release_object **)&slot, o);
        if (old != 0)
            old->release();
    }
};

class lpar;
typedef void (*lpar_init_hook)(u64 *status, lpar *);
typedef void (*lpar_hook)(lpar *);
extern lpar_init_hook const g_lpar_ctors[], g_lpar_ctors_end[];
extern lpar_hook const g_lpar_dtors[], g_lpar_dtors_end[];

class lpar : public auto_release_object, public address_space_base {
public:
    table_entry m_entry;
    linear_table_detail::table m_objects;
    lf_list m_callbacks;
    void *m_start_arg;
    u32 m_state;
#ifdef LPAR_UNIT
    int m_users;
#else
    u32 m_users;
#endif
    bool m_system;
    bool m_restricted;

    lpar(u64 *status, u64 id);
    virtual ~lpar();

    void notify(lf_list *l, int event)
#ifdef LPAR_UNIT
    {
        u64 *prev = &l->m_head;
        u64 cur = *prev;
        while (__builtin_expect(cur != 0, 1)) {
            partition_callback_node *n = (partition_callback_node *)(cur & ~1UL);
            u64 next = n->m_next;
            if (__builtin_expect((next & 1) != 0, 0)) {
                next &= ~1UL;
                if (__builtin_expect(lf_list::compare_and_swap(prev, cur, next) != cur, 0)) {
                    prev = &l->m_head;
                    cur = *prev;
                    continue;
                }
                n->release();
                cur = next;
                continue;
            }
            prev = &n->m_next;
            n->callback()->invoke(this, event);
            cur = next;
        }
    }
#else
    {
        u64 *prev = &l->m_head;
        u64 cur = *prev;
        while (cur != 0) {
            partition_callback_node *n = (partition_callback_node *)(cur & ~1UL);
            u64 next = n->m_next;
            if (next & 1) {
                next &= ~1UL;
                if (lf_list::compare_and_swap(prev, cur, next) != cur) {
                    prev = &l->m_head;
                    cur = *prev;
                    continue;
                }
                n->release();
                cur = next;
                continue;
            }
            prev = &n->m_next;
            n->callback()->invoke(this, event);
            cur = next;
        }
    }
#endif
    void notify_all(int event)
    {
        notify(&m_callbacks, event);
        notify(&g_partition_callbacks, event);
    }

    void release_user();
#ifdef LPAR_UNIT
    long add_user(spin_lock::lock *held);
#else
    int add_user(spin_lock::lock *held);
#endif
    long start(void *arg);
    void destroy();
    long stop();

    spin_lock *lock() { return (spin_lock *)&m_rw_lock; }
};

extern linear_table_detail::table *g_partition_table;

extern __thread lpar *t_partition;

template <class T> class partition_method : public partition_callback {
public:
    T *m_obj;
    void (T::*m_fn)(lpar *, int);

    partition_method(T *obj, void (T::*fn)(lpar *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(lpar *p, int event) { (m_obj->*m_fn)(p, event); }
};

class lpar_object : public auto_release_object {
public:
    char *m_class;
    counted<lpar> m_owner;
    table_entry m_entry;
    lf_node *m_node;

    lpar_object(u64 *status, char *cls, lpar *owner, u64 id);
    virtual ~lpar_object() = 0;
    virtual void started();
    virtual void stopped();
    void on_partition(lpar *p, int event);
};

void partition_object_publish(lpar_object *o);
void partition_object_unpublish(lpar_object *o);

#endif
