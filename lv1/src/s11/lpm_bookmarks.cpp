#define LPM_MONITOR_REF_DTOR
#include "lpm_watch.h"
#include "unit_counter.h"

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

static inline lpm_mark *find_mark(lpm_link *head, u64 id)
{
    for (lpm_link *l = head->following(); l != 0 && l != head; l = l->following()) {
        lpm_mark *m = static_cast<lpm_mark *>(l);
        if (m->m_id == id)
            return m;
    }
    return 0;
}

static inline u64 add_mark(lpm_link *head, lpm_mark *m)
{
    lpm_link *last = head->m_prev;
    if (last == head || last == 0) {
        m->add_ref();
        lpm_link_after(head, m);
        return 0;
    }
    if (find_mark(head, m->m_id) != 0)
        return 4;
    m->add_ref();
    lpm_link_after(last, m);
    return 0;
}

inline lpm_mark::~lpm_mark()
{
    close();
}

u64 lpm_bookmarks::attach()
{
    if (m_node != 0)
        return 4;
    auto_release_object *o = m_owner.owner;
    if (!lpm_alive(o))
        return 3;
    lpm_callback_node *n = new (sizeof(member_lpm_callback<lpm_bookmarks>))
        lpm_callback_node(&static_cast<lpm *>(o)->m_hooks, (member_lpm_callback<lpm_bookmarks> *)0,
                          this, &lpm_bookmarks::on_event);
    m_node = lf_of(n);
    return n != 0 ? 0 : 1;
}

void lpm_mark::write(u16 bits)
{
    u32 tb;
    do {
        __asm__ volatile("mftb %0" : "=r"(tb));
    } while (__builtin_expect(tb == 0, 0));
    u64 b = bits;
    u64 mode = m_mode;
    u64 m = b & m_value;
    if (m != b)
        return;
    u64 v = (u64)tb | (((mode << 32) & 0xffff00000000UL) | ((m << 48) & 0x0fff000000000000UL));
    __asm__ volatile("nop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\t"
                     "mtspr 1020,%0\n\t"
                     "nop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop"
                     : : "r"(v));
}

void lpm_ppe_mark::detach()
{
    lpm_ppe_watch *w = m_watch;
    if (__builtin_expect(w != 0, 1) && __builtin_expect(m_node != 0, 1)) {
        w->m_marks.remove(m_node);
        m_node = 0;
    }
    if (__builtin_expect((long)m_watch.m_ptr, 1) && __builtin_expect(m_watch.m_ptr->monitor() != 0, 1)) {
        m_watch.m_ptr->monitor()->m_targets->remove(m_watch.m_ptr, false);
        lpm_ppe_watch *old = m_watch.m_ptr;
        m_watch.m_ptr = 0;
        if (old != 0)
            old->release();
    }
}

void lpm_spe_mark::detach()
{
    lpm_spe_watch *w = m_watch;
    if (__builtin_expect(w != 0, 0) && __builtin_expect(m_node != 0, 0)) {
        w->m_marks.remove(m_node);
        m_node = 0;
    }
    if (__builtin_expect(m_watch.get() != 0, 0) && __builtin_expect(m_watch->monitor() != 0, 1)) {
        m_watch->monitor()->m_targets->remove(m_watch, false);
        m_watch = 0;
    }
}

lpm_bookmarks::~lpm_bookmarks()
{
}

lpm_spe_mark::lpm_spe_mark(u64 *status, lpm *o, logical_spe *spe, lpm_bookmark *req)
    : lpm_mark("00", req), m_node(0)
{
    lpm_spe_watch *w = o->m_targets->get_spe(status, spe);
    if (w == 0 || *status != 0) {
        *status = 1;
        return;
    }
    lpm_spe_mark_node *n = new (sizeof(member_spe_mark_callback<lpm_spe_mark>))
        lpm_spe_mark_node(&w->m_marks, (member_spe_mark_callback<lpm_spe_mark> *)0,
                          this, &lpm_spe_mark::on_event);
    m_node = lf_of(n);
    if (n == 0) {
        o->m_targets->remove(w, false);
        *status = 1;
        return;
    }
    m_watch = w;
}

lpm_ppe_mark::lpm_ppe_mark(u64 *status, lpm *o, lpm_ppe_target *ppe, lpm_bookmark *req)
    : lpm_mark("0", req), m_node(0)
{
    lpm_ppe_watch *w = o->m_targets->get_ppe(status, ppe);
    if (w == 0 || *status != 0) {
        *status = 1;
        return;
    }
    lpm_mark_node *n = new (sizeof(member_mark_callback<lpm_ppe_mark>))
        lpm_mark_node(&w->m_marks, (member_mark_callback<lpm_ppe_mark> *)0,
                      this, &lpm_ppe_mark::on_event);
    m_node = lf_of(n);
    if (n == 0) {
        o->m_targets->remove(w, false);
        *status = 1;
        return;
    }
    m_watch = w;
}

long lpm_bookmarks::remove(u64 id)
{
    spin_lock::lock g(&m_lock);
    lpm_mark *m = find_mark(&m_head, id);
    if (m == 0)
        return 3;
    lpm_mark *e = find_mark(&m_head, m->m_id);
    if (e != 0) {
        e->release();
        lpm_unlink(e);
    }
    m->close();
    return 0;
}

void lpm_spe_mark::on_event(void *, void *, int event)
{
    if (event == 1)
        write(2);
    else if (event == 2)
        close();
    else if (event == 0)
        write(1);
}

void lpm_ppe_mark::on_event(void *, int event)
{
    if (__builtin_expect(m_state == 1, 0))
        return;
    if (event == 1)
        write(2);
    else if (event == 2)
        close();
    else if (event == 0)
        write(1);
}

void *lpm_bookmarks::add_ppe(u64 *status, lpar_object *t, lpm_bookmark *req)
{
    spin_lock::lock g(&m_lock);
    if (find_mark(&m_head, t->m_entry.m_id) != 0) {
        *status = 4;
        return 0;
    }
    auto_release_object *o = m_owner.owner;
    lpm_ppe_mark *m = new (std::nothrow)
        lpm_ppe_mark(status, lpm_alive(o) ? static_cast<lpm *>(o) : 0, (lpm_ppe_target *)t, req);
    if (m == 0)
        *status = 1;
    if (m != 0 && *status != 0)
        m->close();
    if (m == 0 || *status != 0)
        return 0;
    *status = add_mark(&m_head, m);
    return m;
}

void *lpm_bookmarks::add_spe(u64 *status, lpar_object *t, lpm_bookmark *req)
{
    spin_lock::lock g(&m_lock);
    if (find_mark(&m_head, t->m_entry.m_id) != 0) {
        *status = 4;
        return 0;
    }
    auto_release_object *o = m_owner.owner;
    lpm_spe_mark *m = new (std::nothrow)
        lpm_spe_mark(status, lpm_alive(o) ? static_cast<lpm *>(o) : 0, (logical_spe *)t, req);
    if (m == 0) {
        *status = 4;
        return 0;
    }
    if (*status != 0) {
        m->close();
        return 0;
    }
    *status = add_mark(&m_head, m);
    return m;
}

long lpm_bookmarks::shutdown()
{
    spin_lock::lock g(&m_lock);
    lpm_link *l = m_head.following();
    if (l != &m_head && l != 0) {
        do {
            lpm_mark *m = static_cast<lpm_mark *>(l);
            lpm_unlink(m);
            m->close();
            m->release();
            l = l->following();
        } while (l != &m_head);
        if (m_node != 0) {
            auto_release_object *o = m_owner.owner;
            if (lpm_alive(o)) {
                static_cast<lpm *>(o)->m_hooks.remove(m_node);
                m_node = 0;
            }
        }
        lpm_forget(&m_owner);
    }
    return 0;
}

void lpm_bookmarks::on_event(void *, int event)
{
    if (event == 2)
        shutdown();
}

lpm_bookmarks::lpm_bookmarks(u64 *status, lpm *o)
{
    m_owner.owner = o;
    if (o != 0)
        o->attach(&m_owner);
    m_node = 0;
    u64 rc = attach();
    if (rc != 0 && m_node != 0) {
        auto_release_object *p = m_owner.owner;
        if (lpm_alive(p)) {
            static_cast<lpm *>(p)->m_hooks.remove(m_node);
            m_node = 0;
        }
    }
    *status = rc;
}

lpm_spe_mark::~lpm_spe_mark()
{
}

lpm_ppe_mark::~lpm_ppe_mark()
{
}

static iosys_unit s_iosys_unit;
