#define LPM_SIGNAL_DETACH_ATTR __attribute__((noinline))
#define SPIN_LOCK_LATE_LOCK
#include "lpm_signal.h"
#include "lpm.h"
#include "lpm_watch.h"
#include "lpar.h"
#include "cellos_std.h"

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

struct lpm_spe_number {
    u32 m_x0;
    u32 m_spe;
};
struct lpm_spe_ctx {
    char pad0[0x40];
    lpm_spe_number *m_number;
};
struct lpm_spe_hw {
    char pad0[0x78];
    lpm_spe_ctx *m_ctx;
};
struct lpm_spe_source {
    char pad0[0x98];
    lpm_spe_hw *m_hw;
};

class lpm_slot : public auto_release_object, public lpm_link {
public:
    spin_lock m_lock;
    u64 m_group;
    lpm_signal_group *m_signal;
    lpm *m_lpm;
    lf_node *m_hook;
    bool m_enabled;

    lpm_slot(u64 *status, u64 group, const lpm_signal_setting *req, lpm *o);
    virtual ~lpm_slot()
    {
        if (__builtin_expect(m_signal != 0, 1))
            delete m_signal;
    }
    virtual void remove();
    virtual lpm_slot *find(const lpm_signal_setting *key, lpm_link *end)
    {
        return this;
    }

    void on_event(void *source, int event);

    static lpm_slot *of(lpm_link *l) { return static_cast<lpm_slot *>(l); }
    void unlink()
    {
        lpm_link *l = this;
        lpm_link *p = l->m_prev, *n = l->m_next;
        p->m_next = n;
        n->m_prev = p;
    }
};

class lpm_slot_ppe : public lpm_slot {
public:
    lpm_ppe_watch *m_target;
    lf_node *m_target_hook;

    lpm_slot_ppe(u64 *status, u64 group, const lpm_signal_setting *req, lpm *o,
                 lpar_object *spe);
    ~lpm_slot_ppe()
    {
        if (m_target != 0)
            m_target->release();
    }
    void remove();
    lpm_slot *find(const lpm_signal_setting *key, lpm_link *end);
    void on_event(void *source, int event);
};

class lpm_slot_spe : public lpm_slot {
public:
    lpm_spe_watch *m_target;
    lf_node *m_target_hook;

    lpm_slot_spe(u64 *status, u64 group, const lpm_signal_setting *req, lpm *o,
                   lpar_object *spe);
    ~lpm_slot_spe()
    {
        if (m_target != 0)
            m_target->release();
    }
    void remove();
    lpm_slot *find(const lpm_signal_setting *key, lpm_link *end);
    void on_event(void *source, void *hw, int event);
};

lpm *lpm_holder_get(lpm_holder *h)
{
    spin_lock::lock g(&h->m_lock);
    return h->m_lpm;
}

lpm_slot::lpm_slot(u64 *status, u64 group, const lpm_signal_setting *req, lpm *o)
    : m_group(group), m_signal(0), m_lpm(o), m_hook(0), m_enabled(false)
{
    bool bad = __builtin_expect(group == 0, 0) || __builtin_expect(group > 60, 0);
    if (bad) {
        *status = LPM_PRESENT_TAG | 1;
        return;
    }
    lpm_signal_group *g = make_lpm_signal_group(status, group, o->m_mmio_base);
    if (__builtin_expect(g == 0, 0)) {
        if (*status == 0)
            *status = 1;
        else if (*status == 3)
            *status = LPM_PRESENT_TAG | 2;
        else
            *status = 9;
        return;
    }
    m_signal = g;
    u64 rc = g->try_set(req);
    *status = rc;
    if (__builtin_expect(rc != 0, 0))
        return;
    m_hook = lf_of(new (sizeof(member_lpm_callback<lpm_slot>))
        lpm_callback_node(&o->m_hooks, (member_lpm_callback<lpm_slot> *)0, this, &lpm_slot::on_event));
    if (m_hook == 0) {
        *status = 1;
        return;
    }
    *status = rc;
}

void lpm_slot::on_event(void *source, int event)
{
    if (__builtin_expect(!m_enabled, 0))
        return;
    switch (event) {
    case 1:
        m_signal->detach();
        break;
    case 2:
        remove();
        break;
    case 0:
        m_signal->attach();
        break;
    }
}

lpm_slot *lpm_slot_ppe::find(const lpm_signal_setting *key, lpm_link *end)
{
    u64 x18 = key->m_x18, x10 = key->m_x10;
    for (lpm_link *l = this; l != end; l = l->following()) {
        lpm_slot *s = of(l);
        lpm_signal_group *g = s->m_signal;
        bool same18 = x18 == g->m_setting.m_x18;
        if (__builtin_expect(g->m_setting.m_x10 == x10, 0) && __builtin_expect(same18, 0)) {
            if (__builtin_expect(m_group == 6, 0) || __builtin_expect(m_group == 7, 0)) {
                if (__builtin_expect(key->m_signal == g->m_setting.m_signal, 0))
                    return s;
            } else
                return s;
        }
    }
    return 0;
}

lpm_slot *lpm_slot_spe::find(const lpm_signal_setting *key, lpm_link *end)
{
    u64 x18 = key->m_x18, x10 = key->m_x10;
    for (lpm_link *l = this; l != end; l = l->following()) {
        lpm_slot *s = of(l);
        lpm_signal_group *g = s->m_signal;
        bool same18 = x18 == g->m_setting.m_x18;
        if (__builtin_expect(g->m_setting.m_x10 == x10, 0) && __builtin_expect(same18, 0)) {
            if (__builtin_expect(m_group == 17, 0) || __builtin_expect(m_group == 18, 0)) {
                if (__builtin_expect(key->m_signal == g->m_setting.m_signal, 0))
                    return s;
            } else
                return s;
        }
    }
    return 0;
}

u64 lpm_signal_none(lpm *o)
{
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LPM_NOT_PRESENT;
    for (u64 i = 0; i < 61; i++) {
        lpm_link *head = &o->m_slots[i];
        lpm_link *l = head->m_next;
        if (l == head || l == 0)
            continue;
        do {
            lpm_slot::of(l)->remove();
            l = l->following();
        } while (l != head);
    }
    return 0;
}

void lpm_slot_ppe::on_event(void *source, int event)
{
    if (__builtin_expect(!m_enabled, 0))
        return;
    switch (event) {
    case 1: {
        spin_lock::guard g(&m_lock);
        m_signal->detach();
        m_signal->m_setting.m_bit = -1;
        break;
    }
    case 2:
        remove();
        break;
    case 0: {
        spin_lock::guard g(&m_lock);
        m_signal->m_setting.m_bit =
            ((lpm_spe_source *)source)->m_hw->m_ctx->m_number->m_spe;
        m_signal->attach();
        break;
    }
    }
}

void lpm_slot_spe::on_event(void *source, void *hw, int event)
{
    if (__builtin_expect(!m_enabled, 0))
        return;
    switch (event) {
    case 1: {
        lpm *o = m_lpm;
        u32 bits;
        {
            spin_lock::guard g(&m_lock);
            m_signal->detach();
            m_signal->m_setting.m_bit = -1;
            bits = o->m_control & 0x600;
        }
        if (bits != 0) {
            spin_lock::late_lock g(&o->m_regs.m_lock);
            o->m_regs.modify(&g, LPM_REG_PM_CONTROL, ~0x600u, 0x600);
        }
        break;
    }
    case 2:
        remove();
        break;
    case 0: {
        lpm *o = m_lpm;
        u32 bits;
        {
            spin_lock::guard g(&m_lock);
            m_signal->m_setting.m_bit = *(u64 *)hw;
            m_signal->attach();
            bits = o->m_control & 0x600;
        }
        if (bits != 0) {
            spin_lock::late_lock g(&o->m_regs.m_lock);
            o->m_regs.modify(&g, LPM_REG_PM_CONTROL, bits, 0x600);
        }
        break;
    }
    }
}

void lpm_entry()
{
    if (__builtin_expect(lpm_platform_allows(), 1)) {
        g_lpm_holder.m_lock.m_word = 0;
        g_lpm_holder.m_lpm = 0;
    }
}

u64 lpm_attach_trace(lpm *o, lpm_trace *t)
{
    if (__builtin_expect(lpm_cas32(&o->m_traced, 0, 1) != 0, 0))
        return 4;
    o->m_trace = t;
    return 0;
}

lpm_slot_ppe::lpm_slot_ppe(u64 *status, u64 group, const lpm_signal_setting *req,
                           lpm *o, lpar_object *spe)
    : lpm_slot(status, group, req, o), m_target(0), m_target_hook(0)
{
    if (__builtin_expect(*status != 0, 0))
        return;
    if (__builtin_expect(spe == 0, 0)) {
        *status = 0;
        return;
    }
    lpm_ppe_watch *t = m_lpm->m_targets->get_ppe(status, (lpm_ppe_target *)spe);
    if (__builtin_expect(t == 0, 0) || __builtin_expect(*status != 0, 0)) {
        *status = 1;
        return;
    }
    m_target_hook = lf_of(new (sizeof(member_mark_callback<lpm_slot_ppe>))
        lpm_mark_node(&t->m_marks, (member_mark_callback<lpm_slot_ppe> *)0, this,
                     &lpm_slot_ppe::on_event));
    if (m_target_hook == 0) {
        m_lpm->m_targets->remove(t, false);
        *status = 1;
        return;
    }
    t->add_ref();
    lpm_ppe_watch *old = m_target;
    m_target = t;
    if (old != 0)
        old->release();
    *status = 0;
}

lpm_slot_spe::lpm_slot_spe(u64 *status, u64 group, const lpm_signal_setting *req,
                               lpm *o, lpar_object *spe)
    : lpm_slot(status, group, req, o), m_target(0), m_target_hook(0)
{
    if (__builtin_expect(*status != 0, 0))
        return;
    if (__builtin_expect(spe == 0, 0)) {
        *status = 0;
        return;
    }
    lpm_spe_watch *t = m_lpm->m_targets->get_spe(status, (logical_spe *)spe);
    if (__builtin_expect(t == 0, 0) || __builtin_expect(*status != 0, 0)) {
        *status = 1;
        return;
    }
    m_target_hook = lf_of(new (sizeof(member_spe_mark_callback<lpm_slot_spe>))
        lpm_spe_mark_node(&t->m_marks, (member_spe_mark_callback<lpm_slot_spe> *)0, this,
                       &lpm_slot_spe::on_event));
    if (m_target_hook == 0) {
        m_lpm->m_targets->remove(t, false);
        *status = 1;
        return;
    }
    t->add_ref();
    lpm_spe_watch *old = m_target;
    m_target = t;
    if (old != 0)
        old->release();
    *status = 0;
}

u64 lpm::add_slot(u64 group, lpm_slot *s, lpm_signal_setting *cur)
{
    lpm_signal_setting old;
    {
        spin_lock::lock g(&m_lock);
        if (__builtin_expect(m_state == 4, 0))
            return LPM_NOT_PRESENT;
        lpm_link *head = &m_slots[group];
        lpm_link *l = head->m_next;
        lpm_slot *first = (l == head || l == 0) ? 0 : lpm_slot::of(l);
        if (__builtin_expect(first == 0, 1)) {
            lpm_link *n = s;
            n->m_prev = head;
            n->m_next = l;
            l->m_prev = n;
            head->m_next = n;
            s->add_ref();
            s->m_signal->attach();
            s->m_enabled = true;
            return 0;
        }
        lpm_signal_setting want;
        {
            spin_lock::lock gs(&s->m_signal->m_lock);
            want = s->m_signal->m_setting;
        }
        lpm_slot *clash = first->find(&want, head);
        if (clash != 0) {
            {
                spin_lock::lock gc(&clash->m_signal->m_lock);
                old = clash->m_signal->m_setting;
            }
            clash->remove();
        }
        lpm_link *n = s;
        lpm_link *next = head->m_next;
        n->m_prev = head;
        n->m_next = next;
        head->m_next = n;
        next->m_prev = n;
        s->add_ref();
        s->m_signal->attach();
        s->m_enabled = true;
    }
    *cur = old;
    return 0;
}

void lpm_slot::remove()
{
    if (__builtin_expect(m_hook != 0, 1) && __builtin_expect(m_lpm != 0, 0)) {
        m_lpm->m_hooks.remove(m_hook);
        m_hook = 0;
    }
    m_enabled = false;
    m_signal->detach();
    unlink();
    release();
}

void lpm_slot_spe::remove()
{
    lpm_spe_watch **target = &m_target;
    if (__builtin_expect(m_target != 0, 1) && __builtin_expect(m_target_hook != 0, 1))
        (*target)->m_marks.remove(m_target_hook);
    if (__builtin_expect(*target != 0, 1) && __builtin_expect((*target)->monitor() != 0, 0)) {
        (*target)->monitor()->m_targets->remove(*target, false);
        lpm_spe_watch *t = *target;
        *target = 0;
        if (t != 0)
            t->release();
    }
    lpm_slot::remove();
}

void lpm_slot_ppe::remove()
{
    lpm_ppe_watch **target = &m_target;
    if (__builtin_expect(m_target != 0, 1) && __builtin_expect(m_target_hook != 0, 1))
        (*target)->m_marks.remove(m_target_hook);
    if (__builtin_expect(*target != 0, 1) && __builtin_expect((*target)->monitor() != 0, 0)) {
        (*target)->monitor()->m_targets->remove(*target, false);
        lpm_ppe_watch *t = *target;
        *target = 0;
        if (t != 0)
            t->release();
    }
    lpm_slot::remove();
}

inline void lpm::notify(int event)
{
    u64 *prev = &m_hooks.m_head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        lpm_callback_node *n = (lpm_callback_node *)(cur & ~1UL);
        u64 next = n->m_next;
        bool marked = next & 1;
        if (__builtin_expect(marked, 0)) {
            next &= ~1UL;
            if (__builtin_expect(lf_list::compare_and_swap(prev, cur, next) != cur, 0)) {
                prev = &m_hooks.m_head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        cur = next;
        n->callback()->invoke(this, event);
    }
}

class holder_guard {
public:
    spin_lock *m_lock;
    u32 m_msr;
    bool m_held;

    holder_guard(spin_lock *l) : m_lock(l), m_held(true)
    {
        register u64 msr __asm__("r0");
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        u64 saved = msr;
        m_msr = saved;
        __asm__("" : "+m"(*this));
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&m_lock->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(saved));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(m_lock->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    ~holder_guard()
    {
        __asm__("" : "+m"(*this));
        if (__builtin_expect(m_held, 1)) {
            spin_lock *l = m_lock;
            u32 msr = m_msr;
            __asm__ volatile("lwsync" ::: "memory");
            l->m_word = 0;
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
        }
    }
};

long lpm_detach(lpm *o, int all)
{
    {
        spin_lock::lock g(&o->m_lock);
        if (__builtin_expect(o->m_state == 4, 0))
            return 0;
        {
            spin_lock::late_lock gr(&o->m_regs.m_lock);
            o->m_regs.modify(&gr, LPM_REG_PM_CONTROL, 0, 0x80000000);
        }
        o->notify(2);
        o->m_targets = 0;
        o->m_bookmarks = 0;
        o->m_state = 4;
    }
    if (__builtin_expect(lpm_cas32(&o->m_traced, 1, 0) == 1, 1))
        o->m_trace = 0;
    partition_object_unpublish(o);
    if (__builtin_expect(all, 1)) {
        holder_guard g(&g_lpm_holder.m_lock);
        if (__builtin_expect(g_lpm_holder.m_lpm == o, 1)) {
            lpm *old = g_lpm_holder.m_lpm;
            g_lpm_holder.m_lpm = 0;
            if (old != 0)
                old->release();
        }
    }
    return 0;
}

void lpm::stopped()
{
    lpm_detach(this, 1);
}

void lpm::started()
{
    lpm_detach(this, 1);
}

lpm::~lpm()
{
    lpm_detach(this, 1);
}

lpm::lpm(u64 *status, lpar *owner, u32 node, u64 base)
    : lpar_object(status, g_lpm_class, owner, 0), m_state(0), m_traced(0),
      m_node_id(node), m_mmio_base(base), m_regs(base), m_hid0(0), m_control(0)
{
    if (__builtin_expect(*status != 0, 0)) {
        *status = 1;
        return;
    }
    add_ref();
    m_targets = new (std::nothrow) lpm_targets(status, this);
    if (__builtin_expect(m_targets == 0, 0) || __builtin_expect(*status != 0, 0)) {
        *status = 1;
        release();
        return;
    }
    m_bookmarks = new (std::nothrow) lpm_bookmarks(status, this);
    if (__builtin_expect(m_bookmarks == 0, 0) || __builtin_expect(*status != 0, 0)) {
        *status = 1;
        release();
        return;
    }
    u64 rc;
    {
        holder_guard g(&g_lpm_holder.m_lock);
        rc = 4;
        if (__builtin_expect(g_lpm_holder.m_lpm == 0, 1)) {
            add_ref();
            lpm *old = g_lpm_holder.m_lpm;
            g_lpm_holder.m_lpm = this;
            rc = 0;
            if (old != 0)
                old->release();
        }
    }
    *status = rc;
    release();
}

u64 lpm_check_stopped(lpm *o)
{
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LPM_NOT_PRESENT;
    if (__builtin_expect(o->m_state != 2, 0))
        return 5;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        o->m_regs.modify(&gr, LPM_REG_PM_CONTROL, 0, 0x80000000);
    }
    o->notify(1);
    o->m_state = 0;
    return 0;
}

u64 lpm_check_running(lpm *o)
{
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LPM_NOT_PRESENT;
    if (__builtin_expect(o->m_state != 0, 0))
        return 5;
    o->notify(0);
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        o->m_regs.modify(&gr, LPM_REG_PM_CONTROL, 0x80000000, 0x80000000);
    }
    o->m_state = 2;
    return 0;
}

static inline u64 lpm_signal_clear(lpm *o, u64 group, lpm_signal_setting *req,
                                   lpm_signal_setting *cur)
{
    spin_lock::lock g(&o->m_lock);
    if (o->m_state == 4)
        return LPM_NOT_PRESENT;
    lpm_link *head = &o->m_slots[group];
    lpm_link *l = head->m_next;
    if (l == head || __builtin_expect(l == 0, 1))
        return 0;
    lpm_slot *first = lpm_slot::of(l);
    if (__builtin_expect(first == 0, 0))
        return 0;
    lpm_signal_setting key = *req;
    switch (group) {
    case 6: case 7: case 17: case 18:
        key.m_signal = key.m_x20;
        break;
    }
    lpm_slot *s = first->find(&key, head);
    if (__builtin_expect(s == 0, 1))
        return 0;
    *cur = s->m_signal->m_setting;
    s->remove();
    return 0;
}

u64 lpm_signal_set(lpm *o, u64 group, lpm_signal_setting *req, lpm_signal_setting *cur)
{
    if (__builtin_expect(req->m_signal != 0, 1)) {
        u64 status = 1;
        lpm_slot *s = new (std::nothrow) lpm_slot(&status, group, req, o);
        if (__builtin_expect(s == 0, 0) || __builtin_expect(status != 0, 0))
            return status;
        return o->add_slot(group, s, cur);
    }
    return lpm_signal_clear(o, group, req, cur);
}

static inline void lpm_no_privileges(lpm_privileges *p)
{
    p->m_count = 0;
    p->m_mask = 0;
    p->m_p0 = false;
    p->m_p1 = false;
    p->m_p2 = false;
    p->m_p3 = false;
    p->m_p4 = false;
    p->m_p5 = false;
    p->m_p6 = false;
    p->m_p7 = false;
    p->m_p8 = false;
    p->m_p9 = false;
    p->m_p10 = false;
}

u64 lpm_signal_set_spe(lpm *o, u64 group, lpar_object *spe, lpm_signal_setting *req,
                         lpm_signal_setting *cur)
{
    lpm_privileges p;
    lpm_no_privileges(&p);
    lpm_get_privileges(o->m_node_id, &p);
    if (__builtin_expect(spe == 0, 0) && __builtin_expect(!p.m_p6, 1))
        return LPM_PRESENT_TAG | 4;
    if (__builtin_expect(req->m_signal != 0, 1)) {
        u64 status = 1;
        lpm_slot_spe *s = new (std::nothrow) lpm_slot_spe(&status, group, req, o, spe);
        if (__builtin_expect(s == 0, 0) || __builtin_expect(status != 0, 0))
            return status;
        return o->add_slot(group, s, cur);
    }
    return lpm_signal_clear(o, group, req, cur);
}

u64 lpm_signal_set_ppe(lpm *o, u64 group, lpar_object *spe, lpm_signal_setting *req,
                       lpm_signal_setting *cur)
{
    lpm_privileges p;
    lpm_no_privileges(&p);
    lpm_get_privileges(o->m_node_id, &p);
    if (__builtin_expect(spe == 0, 0) && __builtin_expect(!p.m_p5, 1))
        return LPM_PRESENT_TAG | 3;
    if (__builtin_expect(req->m_signal != 0, 1)) {
        u64 status = 1;
        lpm_slot_ppe *s = new (std::nothrow) lpm_slot_ppe(&status, group, req, o, spe);
        if (__builtin_expect(s == 0, 0) || __builtin_expect(status != 0, 0))
            return status;
        return o->add_slot(group, s, cur);
    }
    return lpm_signal_clear(o, group, req, cur);
}
