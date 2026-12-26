#include "ux_fs.h"
#include "ux_timer.h"

int do_select(int nfds, u64 readfds, u64 writefds, u64 exceptfds, u64 timeout);

static inline PThread *waiter_thread(select_waiter *w)
{
    return reinterpret_cast<PThread *>(w->m_thread);
}

int select_merge(select_waiter *w, u64 *r, u64 *wr, u64 *e);
int select_wait(select_waiter *w, int nfds);

int do_select(int nfds, u64 readfds, u64 writefds, u64 exceptfds, u64 timeout)
{
    if ((unsigned int)nfds > 63)
        return -11;
    PThread *t = current_pthread();
    Process *p = t->m_process;
    long tv[2];
    tv[1] = 0;
    tv[0] = 0;
    if (timeout != 0 && p->copy_user(timeout, (char *)tv, 16, 1, 0, 0) != 0)
        return -11;
    u64 r = 0, w = 0, e = 0;
    if (readfds != 0 && p->copy_user(readfds, (char *)&r, 8, 8, 0, 0) != 0)
        return -256;
    if (writefds != 0 && p->copy_user(writefds, (char *)&w, 8, 8, 0, 0) != 0)
        return -256;
    if (exceptfds != 0 && p->copy_user(exceptfds, (char *)&e, 8, 8, 0, 0) != 0)
        return -256;
    select_waiter *sw = new (std::nothrow) select_waiter((PThread *)t);
    if (select_waiter_status(sw) != 0)
        return -9;
    int rc = sw->collect(nfds, &r, &w, &e);
    if (rc == -1) {
        delete sw;
        return rc;
    }
    timeout_timer timer(p);
    if (rc == 0) {
        if (timeout != 0) {
            u64 now = get_timebase();
            now += ps_to_ticks(tv[0] * 1000000000000L);
            timer.m_deadline = now + ps_to_ticks(tv[1] * 1000000L);
            ux_timer::insert(&timer);
        }
        int cause = select_wait(sw, nfds);
        switch (cause) {
        case 0:
            break;
        case 8:
            sw->notify(0, 8);
            break;
        case 2:
            timer.check();
            delete sw;
            return -13;
        default:
            timer.check();
            sw->notify(0, cause);
            delete sw;
            return -1;
        }
    }
    rc = select_merge(sw, &r, &w, &e);
    if (rc != 0) {
        if (readfds != 0)
            p->copy_user(readfds, (char *)&r, 8, 8, 1, 0);
        if (writefds != 0)
            p->copy_user(writefds, (char *)&w, 8, 8, 1, 0);
        if (exceptfds != 0)
            p->copy_user(exceptfds, (char *)&e, 8, 8, 1, 0);
    }
    delete sw;
    return rc;
}

int select_waiter_status(select_waiter *w)
{
    if (w == 0)
        return 13;
    int status = w->m_status;
    if (status != 0)
        delete w;
    return status;
}

void select_waiter_interrupt(select_waiter *w)
{
    w->m_status = 2;
}

int select_merge(select_waiter *w, u64 *r, u64 *wr, u64 *e)
{
    int n = 0;
    for (int i = 0; i < 64; i++) {
        if (((*r >> i) & 1) != 0 && ((w->m_read >> i) & 1) != 0) {
            n++;
            *r |= 1UL << i;
        } else {
            *r &= ~(1UL << i);
        }
        if (((*wr >> i) & 1) != 0 && ((w->m_write >> i) & 1) != 0) {
            n++;
            *wr |= 1UL << i;
        } else {
            *wr &= ~(1UL << i);
        }
        if (((*e >> i) & 1) != 0 && ((w->m_except >> i) & 1) != 0) {
            n++;
            *e |= 1UL << i;
        } else {
            *e &= ~(1UL << i);
        }
    }
    return n;
}

int select_wait(select_waiter *w, int nfds)
{
    if (waiter_thread(w)->pending() != 0)
        return 2;
    w->m_woken = 1;
    select_slot *s = w->m_slots;
    for (int i = 0; i < nfds; i++, s++) {
        if (s->file != 0)
            s->file->wait(w, s->kinds);
    }
    return waiter_thread(w)->sleep(w, 1);
}

int select_waiter::sleep()
{
    if (m_woken)
        return 0;
    return m_thread->sleep(this, 1);
}

select_waiter::select_waiter(PThread *thread)
{
    m_thread = thread;
    m_status = -1;
    m_woken = 0;
    m_read = 0;
    m_write = 0;
    m_except = 0;
    memset_stub(m_slots, 0, sizeof m_slots);
    m_status = 0;
}

void select_waiter::notify(fs_file *f, int kind)
{
    if (kind == 3)
        return;
    if (m_woken) {
        m_except = 0;
        m_read = 0;
        m_write = 0;
        for (int i = 0; i < 64; i++) {
            fs_file *s = m_slots[i].file;
            if (s == 0)
                continue;
            if (s != f) {
                s->wake(3);
                continue;
            }
            if (s->readable())
                m_read |= 1UL << i;
            if (s->writable())
                m_write |= 1UL << i;
            if (s->has_exception())
                m_except |= 1UL << i;
        }
        m_woken = 0;
    }
    if (kind == 8)
        return;
    m_thread->wake(kind);
}

select_waiter::~select_waiter()
{
}

int select_waiter::collect(int nfds, u64 *r, u64 *w, u64 *e)
{
    m_except = 0;
    m_read = 0;
    m_write = 0;
    Process *p = reinterpret_cast<PThread *>(m_thread)->m_process;
    memset_stub(m_slots, 0, sizeof m_slots);
    int n = 0;
    for (unsigned int i = 0; (int)i < nfds; i++) {
        select_slot *s = &m_slots[i];
        if (((*r >> i) & 1) != 0) {
            fs_file *f = (fs_file *)p->get_file(i);
            if (f == 0)
                return -1;
            if (f->readable()) {
                n++;
                m_read |= 1UL << i;
            } else {
                s->file = f;
                s->kinds |= 1;
            }
        }
        if (((*w >> i) & 1) != 0) {
            fs_file *f = (fs_file *)p->get_file(i);
            if (f == 0)
                return -1;
            if (f->writable()) {
                n++;
                m_write |= 1UL << i;
            } else {
                s->file = f;
                s->kinds |= 2;
            }
        }
        if (((*e >> i) & 1) != 0) {
            fs_file *f = (fs_file *)p->get_file(i);
            if (f == 0)
                return -1;
            if (f->has_exception()) {
                n++;
                m_except |= 1UL << i;
            } else {
                s->file = f;
                s->kinds |= 4;
            }
        }
    }
    return n;
}
