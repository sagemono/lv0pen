#define LPM_MONITOR_REF_DTOR
#define LPM_WATCH_UNIT
#include "lpm_watch.h"

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

static inline lpm *monitor_of(lpm_watch *w)
{
    auto_release_object *o = w->m_owner.owner;
    return lpm_alive(o) ? static_cast<lpm *>(o) : 0;
}

void lpm_watch::shutdown()
{
}

lpm *lpm_watch::monitor()
{
    auto_release_object *o = m_owner.owner;
    return lpm_alive(o) ? static_cast<lpm *>(o) : 0;
}

void lpm_spe_watch::release_spe(bool all)
{
    if (__builtin_expect(m_event_node != 0, 0) && __builtin_expect(m_spe.m_ptr != 0, 0)) {
        m_spe->m_watchers.remove(m_event_node);
        m_event_node = 0;
    }
    if (__builtin_expect(all, 1)) {
        logical_spe *s = m_spe.m_ptr;
        m_spe.m_ptr = 0;
        if (s != 0)
            s->release();
    }
}

void lpm_ppe_watch::release_ppe(bool all)
{
    if (__builtin_expect(m_ppe_node != 0, 0) && __builtin_expect(m_ppe.m_ptr != 0, 0)) {
        m_ppe->m_events.remove(m_ppe_node);
        m_ppe_node = 0;
    }
    if (__builtin_expect(all, 1)) {
        lpm_ppe_target *p = m_ppe.m_ptr;
        m_ppe.m_ptr = 0;
        if (p != 0)
            p->release();
    }
}

u64 lpm_watch::attach()
{
    if (m_node != 0)
        return 4;
    auto_release_object *o = m_owner.owner;
    if (!lpm_alive(o))
        return 3;
    lpm_callback_node *n = new (sizeof(member_lpm_callback<lpm_watch>))
        lpm_callback_node(&static_cast<lpm *>(o)->m_hooks, (member_lpm_callback<lpm_watch> *)0,
                          this, &lpm_watch::on_event);
    m_node = lf_of(n);
    return n != 0 ? 0 : 1;
}

u64 lpm_ppe_watch::watch_threads()
{
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i < n; i++) {
        if (__builtin_expect(m_thread_nodes[i] != 0, 0))
            return 4;
        ppe_context_data *c = m_ctx[i];
        if (__builtin_expect(c == 0, 0))
            return 3;
        thread_callback_node *t = new (sizeof(member_thread_callback<lpm_ppe_watch>))
            thread_callback_node((lf_list *)&c->m_list_a, (member_thread_callback<lpm_ppe_watch> *)0,
                                 this, &lpm_ppe_watch::on_thread);
        m_thread_nodes[i] = lf_of(t);
        if (t == 0)
            return 1;
    }
    return 0;
}

u64 lpm_targets::attach()
{
    if (m_node != 0)
        return 4;
    auto_release_object *o = m_owner.owner;
    if (!lpm_alive(o))
        return 3;
    lpm_callback_node *n = new (sizeof(member_lpm_callback<lpm_targets>))
        lpm_callback_node(&static_cast<lpm *>(o)->m_hooks, (member_lpm_callback<lpm_targets> *)0,
                          this, &lpm_targets::on_event);
    m_node = lf_of(n);
    return n != 0 ? 0 : 1;
}

inline lpm_watch::~lpm_watch()
{
    lpm_forget(&m_owner);
}

lpm_targets::~lpm_targets()
{
}

void lpm_watch::detach(bool all)
{
    if (m_node != 0) {
        auto_release_object *o = m_owner.owner;
        if (lpm_alive(o)) {
            static_cast<lpm *>(o)->m_hooks.remove(m_node);
            m_node = 0;
        }
    }
    if (all)
        lpm_forget(&m_owner);
}

lpm_watch::lpm_watch(u64 *status, const char *kind, lpm *o, u64 id)
    : typed_object("000"), m_kind(kind), m_state(0), m_users(0)
{
    m_owner.owner = o;
    if (o != 0)
        o->attach(&m_owner);
    m_id = id;
    m_node = 0;
    u64 rc = attach();
    if (__builtin_expect(rc != 0, 0))
        detach(true);
    *status = rc;
}

lpm_spe_watch::lpm_spe_watch(u64 *status, lpm *o, logical_spe *spe)
    : lpm_watch(status, "00000", o, spe->m_entry.m_id), m_spe(spe),
      m_event_node(0), m_switch_node(0)
{
    if (*status != 0)
        return;
    u64 rc = 3;
    if (m_spe.m_ptr != 0) {
        lpm_spe_event_node *n = new (sizeof(member_spe_event<lpm_spe_watch>))
            lpm_spe_event_node(&m_spe->m_watchers, (member_spe_event<lpm_spe_watch> *)0,
                               this, &lpm_spe_watch::on_spe_event);
        m_event_node = lf_of(n);
        rc = n != 0 ? 0 : 1;
    }
    if (rc != 0) {
        release_spe(true);
        *status = rc;
        return;
    }
    rc = 4;
    if (m_switch_node == 0) {
        rc = 3;
        if (m_spe.m_ptr != 0) {
            lpm_spe_switch_node *n = new (sizeof(member_spe_switch<lpm_spe_watch>))
                lpm_spe_switch_node(&m_spe->m_watchers2, (member_spe_switch<lpm_spe_watch> *)0,
                                    this, &lpm_spe_watch::on_switch);
            m_switch_node = lf_of(n);
            rc = n != 0 ? 0 : 1;
        }
    }
    if (rc != 0) {
        if (m_switch_node != 0 && m_spe.m_ptr != 0) {
            m_spe->m_watchers2.remove(m_switch_node);
            m_switch_node = 0;
        }
        *status = rc;
        return;
    }
    *status = 0;
}

void lpm_spe_watch::shutdown()
{
    lpm_notify_spe_marks(&m_marks, this, 0, 2);
    if (__builtin_expect(m_switch_node != 0, 0) && __builtin_expect(m_spe.m_ptr != 0, 0)) {
        m_spe->m_watchers2.remove(m_switch_node);
        m_switch_node = 0;
    }
    release_spe(true);
}

void lpm_spe_watch::on_switch(logical_spe *, spe_hw *hw, int event)
{
    if (__builtin_expect(m_state != 1, 0))
        return;
    switch (event) {
    case 4: {
        spin_lock::lock g(&monitor_of(this)->m_lock);
        lpm_notify_spe_marks(&m_marks, this, hw, 1);
        break;
    }
    case 7: {
        spin_lock::lock g(&monitor_of(this)->m_lock);
        lpm_notify_spe_marks(&m_marks, this, hw, 0);
        break;
    }
    }
}

void lpm_ppe_watch::on_thread(ppe_context_data *ctx, bool stopped)
{
    if (m_state != 1)
        return;
    u8 cpu = ctx->m_cpu;
    if (stopped) {
        spin_lock::lock g(&m_lock);
        u8 old = m_stopped;
        m_stopped = old | (1 << (7 - cpu));
        if (old != 0 || m_state != 1)
            return;
        g.release();
        spin_lock::lock m(&monitor_of(this)->m_lock);
        lpm_notify_marks(&m_marks, this, 0);
    } else {
        spin_lock::lock g(&m_lock);
        u8 old = m_stopped;
        u8 now = old & ~(1 << (7 - cpu));
        m_stopped = now;
        if (now != 0 || old == 0 || m_state != 1)
            return;
        g.release();
        spin_lock::lock m(&monitor_of(this)->m_lock);
        lpm_notify_marks(&m_marks, this, 1);
    }
}

lpm_targets::lpm_targets(u64 *status, lpm *o)
{
    m_owner.owner = o;
    if (o != 0)
        o->attach(&m_owner);
    m_node = 0;
    u64 rc = attach();
    if (rc != 0)
        detach_hooks();
    *status = rc;
}

void lpm_ppe_watch::shutdown()
{
    lpm_notify_marks(&m_marks, this, 2);
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i < n; i++) {
        ppe_context_data *c = m_ctx[i];
        lf_node *t = m_thread_nodes[i];
        if (c != 0 && t != 0) {
            ((lf_list *)&c->m_list_a)->remove(t);
            m_ctx[i] = 0;
            m_thread_nodes[i] = 0;
        }
    }
    release_ppe(true);
}

lpm_ppe_watch::lpm_ppe_watch(u64 *status, lpm *o, lpm_ppe_target *ppe)
    : lpm_watch(status, "0000", o, ppe->m_entry.m_id), m_ppe(ppe), m_stopped(0),
      m_ppe_node(0)
{
    m_ctx[0] = 0;
    m_ctx[1] = 0;
    m_thread_nodes[0] = 0;
    m_thread_nodes[1] = 0;
    if (*status != 0)
        return;
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i < n; i++)
        m_ctx[i] = ppe_context::of(m_ppe->m_threads->m_tp[i]);
    m_thread_nodes[1] = 0;
    m_thread_nodes[0] = 0;
    u64 rc = 4;
    if (m_ppe_node == 0) {
        rc = 3;
        if (m_ppe.m_ptr != 0) {
            ppe_callback_node *p = new (sizeof(member_ppe_callback<lpm_ppe_watch>))
                ppe_callback_node(&m_ppe->m_events, (member_ppe_callback<lpm_ppe_watch> *)0,
                                  this, &lpm_ppe_watch::on_ppe_event);
            m_ppe_node = lf_of(p);
            rc = p != 0 ? 0 : 1;
        }
    }
    if (rc != 0) {
        release_ppe(true);
        *status = rc;
        return;
    }
    rc = watch_threads();
    if (rc == 0) {
        if ((void *)t_hv_thread.m_lpm == (void *)ppe->m_threads)
            m_stopped = 0xc0;
    } else {
        unsigned int k = sub_2BF2FC();
        for (unsigned int i = 0; i < k; i++) {
            ppe_context_data *c = m_ctx[i];
            lf_node *t = m_thread_nodes[i];
            if (c != 0 && t != 0) {
                ((lf_list *)&c->m_list_a)->remove(t);
                m_ctx[i] = 0;
                m_thread_nodes[i] = 0;
            }
        }
    }
    *status = rc;
}

long lpm_targets::remove(lpm_watch *w, bool force)
{
    spin_lock::lock g(&m_lock);
    if (__builtin_expect(!force, 0)) {
        u64 n = w->m_users;
        if (__builtin_expect(n != 0, 1)) {
            w->m_users = --n;
            if (n != 0)
                return 0;
        }
    }
    lpm_watch *e = find(w->m_id);
    if (e == 0)
        return 3;
    lpm_unlink(e);
    w->kill();
    return 0;
}

void lpm_spe_watch::on_spe_event(logical_spe *, int event)
{
    if (event == 3)
        monitor_of(this)->m_targets->remove(this, true);
}

void lpm_ppe_watch::on_ppe_event(logical_ppe *, int event)
{
    if (event == 5)
        monitor_of(this)->m_targets->remove(this, true);
}

void lpm_watch::on_event(void *, int event)
{
    if (event == 1)
        lpm_cas32(&m_state, 1, 0);
    else if (event == 2)
        monitor_of(this)->m_targets->remove(this, true);
    else if (event == 0)
        lpm_cas32(&m_state, 0, 1);
}

lpm_spe_watch *lpm_targets::get_spe(u64 *status, logical_spe *spe)
{
    *status = 0;
    spin_lock::lock g(&m_lock);
    lpm_watch *e = find(spe->m_entry.m_id);
    if (e != 0) {
        e->m_users++;
        return static_cast<lpm_spe_watch *>(e);
    }
    auto_release_object *o = m_owner.owner;
    lpm_spe_watch *w = new (std::nothrow)
        lpm_spe_watch(status, lpm_alive(o) ? static_cast<lpm *>(o) : 0, spe);
    if (w == 0)
        *status = 1;
    if (w != 0 && *status != 0)
        w->kill();
    if (w == 0 || *status != 0)
        return 0;
    *status = add(w);
    w->m_users++;
    return w;
}

lpm_ppe_watch *lpm_targets::get_ppe(u64 *status, lpm_ppe_target *ppe)
{
    *status = 0;
    spin_lock::lock g(&m_lock);
    lpm_watch *e = find(ppe->m_entry.m_id);
    if (e != 0) {
        e->m_users++;
        return static_cast<lpm_ppe_watch *>(e);
    }
    auto_release_object *o = m_owner.owner;
    lpm_ppe_watch *w = new (std::nothrow)
        lpm_ppe_watch(status, lpm_alive(o) ? static_cast<lpm *>(o) : 0, ppe);
    if (w == 0)
        *status = 1;
    if (w != 0 && *status != 0)
        w->kill();
    if (w == 0 || *status != 0)
        return 0;
    *status = add(w);
    w->m_users++;
    return w;
}

long lpm_targets::shutdown()
{
    spin_lock::lock g(&m_lock);
    lpm_link *l = m_head.following();
    if (l != &m_head && l != 0) {
        do {
            lpm_watch *w = static_cast<lpm_watch *>(l);
            lpm_unlink(w);
            w->kill();
            l = l->following();
        } while (l != &m_head);
        detach_hooks();
        lpm_forget(&m_owner);
    }
    return 0;
}

void lpm_targets::on_event(void *, int event)
{
    if (event == 2)
        shutdown();
}

lpm_spe_watch::~lpm_spe_watch()
{
}

lpm_ppe_watch::~lpm_ppe_watch()
{
}
