#include "ppe_context.h"
#include "cellos_std.h"
#include "addr_pair.h"

#include "ppe_sched.h"

struct sched_member {
    sched_entity *m_entity;
    auto_release_object *m_part;
    int m_slot;
    unsigned char m_selected;
    bool m_active;

    sched_member(u64 *status, auto_release_object *part);
    void update();
};

class sched_plan : public auto_release_object {
public:
    struct slot {
        u64 duration;
        int member;
        int pad;
    } *m_slots;
    int m_nslots;
    int m_nmembers;
};

class part_sched {
public:
    spin_lock *m_lock;
    sched_member **m_running;
    sched_plan::slot *m_current;
    sched_plan *m_plan;
    sched_member **m_members;
    u64 m_deadline;
    hv_timers *m_timers;
    u64 *m_timer;
    int m_index;

    void set_member(int i, sched_member *m);
    void switch_to(int slot, u64 now);
    void next();
    void remove_member(sched_member *m);
    int set_plan(sched_plan *p, int index, int slot, sched_member *m);
};

void part_sched::set_member(int i, sched_member *m)
{
    m->m_slot = i;
    m_members[i] = m;
}

static inline part_sched *part_sched_at(void *partition)
{
    u64 a, b;
    ADDR_PAIR(a, b, g_tls_part_sched, g_tls_start);
    return (part_sched *)((char *)a + *(u64 *)((char *)partition + 40) - b);
}

part_sched *part_sched_of(void *partition)
{
    return part_sched_at(partition);
}

void *sub_2E0AC8(auto_release_object *part);
void *sub_3AEF48(void *sched, void (*fn)(part_sched *), part_sched *arg);

sched_member::sched_member(u64 *status, auto_release_object *part)
{
    void *pp = sub_2E0AC8(part);
    idle_entity *e = new (std::nothrow) idle_entity(pp, 32);
    m_entity = e;
    if (e != 0)
        e->add_ref();
    m_part = part;
    if (part != 0)
        part->add_ref();
    m_selected = false;
    m_slot = -1;
    m_active = false;
    if (__builtin_expect(m_entity == 0, 0)) {
        if (__builtin_expect(*status == 0, 1))
            *status = 1;
        return;
    }
    spin_lock::lock g((spin_lock *)sub_2E0AC8(part));
    m_entity->m_lpar = *(lpar_ppe **)((char *)part + 120);
}

static inline void member_set(sched_entity *e, bool on)
{
    if (on != e->queued()) {
        if (on) {
            if (--e->m_blocked == -1)
                e->m_queue->push_back(e);
        } else {
            if (++e->m_blocked == 0)
                e->m_queue->remove(e);
        }
    }
}

void sched_member::update()
{
    sched_entity *e = m_entity;
    bool on = false;
    if (m_active)
        on = m_selected == 0;
    member_set(e, on);
}

void fini_part_sched(void *partition)
{
    part_sched *s = part_sched_at(partition);
    if (s->m_plan != 0)
        s->m_plan->release();
}

void init_part_sched(void *, void *partition)
{
    part_sched *s = part_sched_at(partition);
    if (s == 0)
        return;
    s->m_lock = (spin_lock *)partition;
    s->m_running = 0;
    s->m_plan = 0;
    s->m_members = 0;
    s->m_deadline = 0;
    s->m_timers = (hv_timers *)lv1_scheduler((**(ppe_cpu ***)((char *)partition + 16))->id);
    s->m_timer = (u64 *)sub_3AEF48(s->m_timers, (void (*)(part_sched *))&part_sched::next, s);
    s->m_index = 0;
}

void part_sched::switch_to(int i, u64 now)
{
    sched_member **old = m_current ? (sched_member **)m_members[m_current->member] : 0;
    sched_plan::slot *slots = m_plan->m_slots;
    sched_member *m;
    while ((m = m_members[slots[i].member]) == 0)
        if (++i >= m_plan->m_nslots)
            i = 0;
    u64 left = 0x7FFFFFFFFFFFFFFFUL - now;
    u64 d = std::min(slots[i].duration, left);
    m_current = &slots[i];
    m_deadline = now + d;
    m_index = i;
    *m_timer = m_deadline;
    m_timers->set_hdec();
    if ((sched_member *)old == m)
        return;
    int n = m_plan->m_nmembers;
    sched_member *cur = m;
    for (int k = 0; k < n && cur != 0; k++) {
        sched_member *prev = m_running[k];
        m_running[k] = cur;
        sched_entity *e = cur->m_entity;
        if (e == e->m_next) {
            e->m_priority = k + 32;
        } else if (__builtin_expect(e->m_priority != k + 32, 1)) {
            e->m_queue->remove(e);
            e->m_priority = k + 32;
            e->m_queue->push_back(e);
        }
        cur = prev;
        if (cur == m)
            break;
    }
    m->m_active = true;
    member_set(m->m_entity, m->m_selected == 0);
    run_queue_at(m_lock)->schedule();
}

void part_sched::next()
{
    spin_lock::lock g(m_lock);
    int i = m_index + 1;
    if (i >= m_plan->m_nslots)
        i = 0;
    switch_to(i, m_deadline);
}

void part_sched::remove_member(sched_member *m)
{
    int slot = m->m_slot;
    m->m_slot = -1;
    int n = m_plan->m_nmembers;
    m_members[slot] = 0;
    int k;
    for (k = 0; k < n; k++)
        if (m_running[k] == m)
            break;
    if (k < n) {
        sched_entity *e = m->m_entity;
        m->m_active = false;
        if (e->queued() && ++e->m_blocked == 0)
            e->m_queue->remove(e);
        for (; k < n - 1; k++)
            m_running[k] = m_running[k + 1];
        m_running[n - 1] = 0;
    }
    if (m_current->member == slot) {
        int i = m_index + 1;
        if (i >= m_plan->m_nslots)
            i = 0;
        switch_to(i, m_deadline);
    }
}

int part_sched::set_plan(sched_plan *p, int index, int slot, sched_member *m)
{
    u64 size = 8 * p->m_nmembers;
    sched_member **members = (sched_member **)std::malloc(size);
    if (members == 0)
        return 1;
    sched_member **running = (sched_member **)std::malloc(size);
    if (running == 0) {
        std::free(members);
        return 1;
    }
    memset_stub(members, 0, size);
    memset_stub(running, 0, size);
    spin_lock::guard g(m_lock);
    if (m_members != 0)
        std::free(m_members);
    if (m_running != 0) {
        int n = m_plan->m_nmembers;
        for (int k = 0; k < n; k++) {
            sched_member *r = m_running[k];
            if (r != 0) {
                sched_entity *e = r->m_entity;
                r->m_active = false;
                if (e->queued() && ++e->m_blocked == 0)
                    e->m_queue->remove(e);
            }
        }
        std::free(m_running);
    }
    m_members = members;
    m_running = running;
    if (p != 0)
        p->add_ref();
    sched_plan *old = m_plan;
    m_plan = p;
    if (old != 0)
        old->release();
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while ((u32)tb == 0);
    m_deadline = tb;
    m_index = slot;
    m_current = 0;
    sched_entity *e = m->m_entity;
    if (e->queued() && ++e->m_blocked == 0)
        e->m_queue->remove(e);
    m->m_slot = index;
    m_members[index] = m;
    int i = m_index + 1;
    if (i >= m_plan->m_nslots)
        i = 0;
    switch_to(i, m_deadline);
    return 0;
}

#include "unit_counter.h"
static second_unit s_second_unit;
