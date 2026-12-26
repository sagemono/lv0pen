#ifndef LV1_LPM_WATCH_H
#define LV1_LPM_WATCH_H

#include "lpm.h"
#include "lpar.h"
#include "io_irq.h"
#include "logical_console.h"
#include "logical_spe.h"
#include "ppe_context.h"
#include "cellos_std.h"

typedef unsigned char u8;
typedef unsigned short u16;

class lpm_callback {
public:
    virtual ~lpm_callback() { }
    virtual void invoke(void *source, int event) = 0;
};
typedef callback_node<lpm_callback> lpm_callback_node;

class lpm_mark_callback {
public:
    virtual ~lpm_mark_callback() { }
    virtual void invoke(void *watch, int event) = 0;
};
typedef callback_node<lpm_mark_callback> lpm_mark_node;

class lpm_spe_mark_callback {
public:
    virtual ~lpm_spe_mark_callback() { }
    virtual void invoke(void *watch, void *hw, int event) = 0;
};
typedef callback_node<lpm_spe_mark_callback> lpm_spe_mark_node;

class lpm_spe_event {
public:
    virtual ~lpm_spe_event() { }
    virtual void invoke(logical_spe *s, int event) = 0;
};
typedef callback_node<lpm_spe_event> lpm_spe_event_node;

class lpm_spe_switch {
public:
    virtual ~lpm_spe_switch() { }
    virtual void invoke(logical_spe *s, spe_hw *hw, int event) = 0;
};
typedef callback_node<lpm_spe_switch> lpm_spe_switch_node;

class logical_ppe;
class thread_callback {
public:
    virtual ~thread_callback() { }
    virtual void invoke(ppe_context_data *ctx, bool stopped) = 0;
};
typedef callback_node<thread_callback> thread_callback_node;

class ppe_callback {
public:
    virtual ~ppe_callback() { }
    virtual void invoke(logical_ppe *p, int event) = 0;
};
typedef callback_node<ppe_callback> ppe_callback_node;

template <class T> class member_lpm_callback : public lpm_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *source, int event);

    member_lpm_callback(T *obj, void (T::*fn)(void *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *source, int event) { (m_obj->*m_fn)(source, event); }
};
template <class T> class member_mark_callback : public lpm_mark_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *watch, int event);

    member_mark_callback(T *obj, void (T::*fn)(void *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *watch, int event) { (m_obj->*m_fn)(watch, event); }
};
template <class T> class member_spe_mark_callback : public lpm_spe_mark_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *watch, void *hw, int event);

    member_spe_mark_callback(T *obj, void (T::*fn)(void *, void *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *watch, void *hw, int event) { (m_obj->*m_fn)(watch, hw, event); }
};
template <class T> class member_spe_event : public lpm_spe_event {
public:
    T *m_obj;
    void (T::*m_fn)(logical_spe *s, int event);

    member_spe_event(T *obj, void (T::*fn)(logical_spe *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(logical_spe *s, int event) { (m_obj->*m_fn)(s, event); }
};
template <class T> class member_spe_switch : public lpm_spe_switch {
public:
    T *m_obj;
    void (T::*m_fn)(logical_spe *s, spe_hw *hw, int event);

    member_spe_switch(T *obj, void (T::*fn)(logical_spe *, spe_hw *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(logical_spe *s, spe_hw *hw, int event) { (m_obj->*m_fn)(s, hw, event); }
};
template <class T> class member_thread_callback : public thread_callback {
public:
    T *m_obj;
    void (T::*m_fn)(ppe_context_data *ctx, bool stopped);

    member_thread_callback(T *obj, void (T::*fn)(ppe_context_data *, bool)) : m_obj(obj), m_fn(fn) { }
    void invoke(ppe_context_data *ctx, bool stopped) { (m_obj->*m_fn)(ctx, stopped); }
};
template <class T> class member_ppe_callback : public ppe_callback {
public:
    T *m_obj;
    void (T::*m_fn)(logical_ppe *p, int event);

    member_ppe_callback(T *obj, void (T::*fn)(logical_ppe *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(logical_ppe *p, int event) { (m_obj->*m_fn)(p, event); }
};

static inline bool lpm_alive(auto_release_object *o)
{
    return __builtin_expect(o != 0, 1) && __builtin_expect((o->m_count >> 2) != 0, 1);
}

static inline u32 lpm_cas32(u32 *p, u32 expected, u32 v)
{
    u32 old;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
    return old;
}

static inline u32 lpm_swap32(u32 *p, u32 v)
{
    u32 old;
    __asm__ volatile("1: lwarx %0,0,%2\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old) : "r"(v), "r"(p) : "cr0", "memory");
    return old;
}

static inline void lpm_forget(weak_ref *w)
{
    if (w->owner != 0)
        w->owner->detach(w);
}

static inline void lpm_unlink(lpm_link *l)
{
#ifdef LPM_WATCH_UNIT
    lpm_link *p = l->m_prev;
    lpm_link *n = l->m_next;
#else
    lpm_link *n = l->m_next;
    lpm_link *p = l->m_prev;
#endif
    n->m_prev = p;
    p->m_next = n;
}
static inline void lpm_link_after(lpm_link *at, lpm_link *l)
{
    lpm_link *n = at->m_next;
    l->m_prev = at;
    l->m_next = n;
    n->m_prev = l;
    at->m_next = l;
}

static inline void lpm_notify_marks(lf_list *l, void *watch, int event)
{
    u64 *prev = &l->m_head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        lpm_mark_node *n = (lpm_mark_node *)(cur & ~1UL);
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
        n->callback()->invoke(watch, event);
        cur = next;
    }
}
static inline void lpm_notify_spe_marks(lf_list *l, void *watch, void *hw, int event)
{
    u64 *prev = &l->m_head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        lpm_spe_mark_node *n = (lpm_spe_mark_node *)(cur & ~1UL);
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
        n->callback()->invoke(watch, hw, event);
        cur = next;
    }
}

class lpm_ppe_target : public lpar_object {
public:
    char pad58[0x70 - 0x58];
    lf_list m_events;
    lpar_ppe *m_threads;
};

class lpm_watch : public typed_object, public lpm_link {
public:
    spin_lock m_lock;
    const char *m_kind;
    u32 m_state;
    u64 m_users;
    weak_ref m_owner;
    u64 m_id;
    lf_node *m_node;

    lpm_watch(u64 *status, const char *kind, lpm *o, u64 id);
    virtual ~lpm_watch();
    virtual void shutdown();

    lpm *monitor();
    u64 attach();
    void detach(bool all);
    void on_event(void *source, int event);

    void kill()
    {
        if (lpm_swap32(&m_state, 2) <= 1) {
            detach(true);
            shutdown();
#ifdef LPM_WATCH_UNIT
            weak_ref *o = &m_owner;
            if (__builtin_expect(o->owner != 0, 1))
                o->owner->detach(o);
#else
            lpm_forget(&m_owner);
#endif
        }
    }
};

class lpm_spe_watch : public lpm_watch {
public:
    counted<logical_spe> m_spe;
    lf_node *m_event_node;
    lf_node *m_switch_node;
    lf_list m_marks;

    lpm_spe_watch(u64 *status, lpm *o, logical_spe *spe);
    ~lpm_spe_watch();
    void shutdown();
    void release_spe(bool all);
    void on_switch(logical_spe *s, spe_hw *hw, int event);
    void on_spe_event(logical_spe *s, int event);
};

class lpm_ppe_watch : public lpm_watch {
public:
    counted<lpm_ppe_target> m_ppe;
    ppe_context_data *m_ctx[2];
    u8 m_stopped;
    lf_node *m_ppe_node;
    lf_node *m_thread_nodes[2];
    lf_list m_marks;

    lpm_ppe_watch(u64 *status, lpm *o, lpm_ppe_target *ppe);
    ~lpm_ppe_watch();
    void shutdown();
    void release_ppe(bool all);
    u64 watch_threads();
    void on_thread(ppe_context_data *ctx, bool stopped);
    void on_ppe_event(logical_ppe *p, int event);
};

class lpm_targets : public auto_release_object {
public:
    spin_lock m_lock;
    u32 m_pad34;
    LPM_MONITOR_REF m_owner;
    lpm_link m_head;
    lf_node *m_node;

    lpm_targets(u64 *status, lpm *o);
    ~lpm_targets();
    u64 attach();
    long shutdown();
    void on_event(void *source, int event);
    lpm_spe_watch *get_spe(u64 *status, logical_spe *spe);
    lpm_ppe_watch *get_ppe(u64 *status, lpm_ppe_target *ppe);
    long remove(lpm_watch *w, bool force);

#ifdef LPM_WATCH_UNIT
    lpm_watch *find(u64 id)
    {
        lpm_link *l = m_head.following();
        if (l == 0)
            return 0;
        for (; l != &m_head; l = l->following()) {
            lpm_watch *w = static_cast<lpm_watch *>(l);
            if (w->m_id == id)
                return w;
        }
        return 0;
    }
#else
    lpm_watch *find(u64 id)
    {
        for (lpm_link *l = m_head.following(); l != 0 && l != &m_head; l = l->following()) {
            lpm_watch *w = static_cast<lpm_watch *>(l);
            if (w->m_id == id)
                return w;
        }
        return 0;
    }
#endif
    u64 add(lpm_watch *w)
    {
        lpm_link *last = m_head.m_prev;
        if (last == &m_head || last == 0) {
            lpm_link_after(&m_head, w);
            return 0;
        }
        if (find(w->m_id) != 0)
            return 4;
        lpm_link_after(last, w);
        return 0;
    }
    void detach_hooks()
    {
        if (m_node != 0) {
            auto_release_object *o = m_owner.owner;
            if (lpm_alive(o)) {
                static_cast<lpm *>(o)->m_hooks.remove(m_node);
                m_node = 0;
            }
        }
    }
};

class lpm_mark : public typed_object, public lpm_link {
public:
    spin_lock m_lock;
    const char *m_kind;
    u32 m_state;
    u32 m_pad64;
    u32 m_req_kind;
    u64 m_id;
    u64 m_value;
    u16 m_mode;

    lpm_mark(const char *kind, lpm_bookmark *req)
        : typed_object("000"), m_kind(kind), m_state(0)
    {
        m_req_kind = req->m_kind;
        m_id = req->m_id;
        m_value = req->m_value;
        m_mode = req->m_mode;
    }
    virtual ~lpm_mark();
    virtual void write(u16 bits);
    virtual void detach() { }

    void close()
    {
        if (__builtin_expect(lpm_swap32(&m_state, 1) != 1, 1))
            detach();
    }
};

class lpm_spe_mark : public lpm_mark {
public:
    lpm_ref<lpm_spe_watch> m_watch;
    lf_node *m_node;

    lpm_spe_mark(u64 *status, lpm *o, logical_spe *spe, lpm_bookmark *req);
    ~lpm_spe_mark();
    void detach();
    void on_event(void *watch, void *hw, int event);
};

class lpm_ppe_mark : public lpm_mark {
public:
    lpm_ref<lpm_ppe_watch> m_watch;
    lf_node *m_node;

    lpm_ppe_mark(u64 *status, lpm *o, lpm_ppe_target *ppe, lpm_bookmark *req);
    ~lpm_ppe_mark();
    void detach();
    void on_event(void *watch, int event);
};

#endif
