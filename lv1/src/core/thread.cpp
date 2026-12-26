#define CORE_THREAD_CTORS
#include "cellos_core.h"

extern u32 g_thread_slots;
u32 lowest_bit32(u32 v);

#define THREAD_MISUSE(code, msg) \
    CORE_MISUSE((m_wait_reason & 0xFFF00000) | (code), msg)

#define THREAD_MISUSE_READ(code, msg)                                   \
    do {                                                                \
        u32 wr_ = m_wait_reason;                                        \
        CORE_MISUSE((wr_ & 0xFFF00000) | (code), msg);                  \
    } while (0)

inline void Thread::set_run_priority(int prio)
{
    if (m_flags == 0) {
        g_scheduler.dequeue(this);
        m_run_priority = prio;
        g_scheduler.enqueue(this, 1);
    } else if (m_flags & 1) {
        m_run_priority = prio;
        m_waiting_on->reorder(m_waiter);
    } else {
        m_run_priority = prio;
    }
}

inline void Thread::recompute(int cur)
{
    int p = m_base_priority;
    if (p > m_ceiling)
        p = m_ceiling;
    CoreLink *in = &m_inherited;
    if (!in->empty()) {
        int q = static_cast<InheritRecord *>(in->m_next)->m_thread->m_run_priority;
        if (p > q)
            p = q;
    }
    if (p != cur)
        set_run_priority(p);
}

WeakLock *Thread::set_weak(WeakLock *w)
{
    WeakLock *old = m_weak;
    m_weak = w;
    return old;
}

void Thread::clear_weak()
{
    m_weak = 0;
}

__attribute__((used)) inline u32 Thread::is_strict()
{
    return m_strict;
}

__attribute__((used)) inline void Thread::set_wait_reason(u32 reason)
{
    m_wait_reason = reason;
}

u32 Thread::wait_reason()
{
    return m_wait_reason;
}

void (*Thread::set_on_exit(void (*fn)(Thread *)))(Thread *)
{
    void (*old)(Thread *) = m_on_exit;
    m_on_exit = fn;
    return old;
}

void (*Thread::set_on_start(void (*fn)(Thread *)))(Thread *)
{
    void (*old)(Thread *) = m_on_start;
    m_on_start = fn;
    return old;
}

void Thread::on_event7()
{
}

void Thread::on_event10()
{
}

void Thread::on_event11()
{
}

void Thread::on_event12()
{
}

u32 Thread::set_flags(u32 bits)
{
    u32 old = m_user;
    m_user = old | bits;
    return old;
}

void Thread::set_exception(int code, u64 info)
{
    m_exception = code;
    m_exception_info = info;
}

u32 Thread::lock_count()
{
    return m_lock_count;
}

u32 Thread::add_lock()
{
    m_ceilings++;
    return ++m_lock_count;
}

AddressProtectionDomain *Thread::set_domain(AddressProtectionDomain *apd)
{
    AddressProtectionDomain *old = (AddressProtectionDomain *)m_664;
    m_664 = (u64)apd;
    activate_domain(apd);
    return old;
}

terminate_result Thread::_terminate()
{
    if (m_ceilings != 0)
        return TERMINATE_LOCKED;
    if (!m_inherited.empty())
        core_assert("../src/Core/common/Thread.cc", 647,
                    "Thread::_terminate: the thread is inheriting the priority .");
    ThreadContext::_terminate();
    return TERMINATE_OK;
}

__attribute__((used)) inline ThreadBase::~ThreadBase()
{
}

Thread::Thread(const char *, u8 user)
{
    WeakRecord *w = &m_weak_record;
    CoreLink *in = &m_inherited;
    w->m_status = 255;
    m_ceiling = 31;
    m_flags = 0x30;
    m_user = user ? 0x80000000 : 0;
    m_strict = 0;
    m_wait_reason = 0x400000;
    w->m_counted = 1;
    m_lock_count = 0;
    m_dispatchable = 1;
    w->m_prev = w;
    w->m_thread = this;
    m_ceilings = 0;
    m_waiting_on = 0;
    m_pending = 0;
    in->m_prev = in;
    m_run_priority = 0;
    m_base_priority = 0;
    m_weak = 0;
    w->m_next = w;
    in->m_next = in;
}

void Thread::vfn8()
{
    if (m_flags == 0)
        g_scheduler.dequeue(this);
    m_flags = (m_flags & 0xF00) | 0x30;
    if (m_relay != 0)
        m_relay->terminate();
}

u32 allocate_thread_slot()
{
    u32 s = nucleus_lock();
    if ((g_thread_slots | 0x80000000) == ~0u) {
        nucleus_unlock(s);
        return 0;
    }
    u32 bit = 1 << lowest_bit32(~g_thread_slots);
    g_thread_slots |= bit;
    nucleus_unlock(s);
    return bit;
}

Thread::~Thread()
{
    CORE_FATAL_WHILE(!(m_flags & 0xF0), (m_wait_reason & 0xFFF00000) | 0x70F,
                     "Thread:~Thread(): The target Thread object is not in dormant state.\n",
                     this);
}

void Thread::block(Waitable *on, Waiter *w, u8 flag)
{
    if (!flag && m_weak != 0)
        m_weak->release(this, 1);
    u32 s = nucleus_lock();
    m_waiting_on = on;
    m_waiter = w;
    m_wait_flag = flag;
    if (m_flags == 0) {
        m_flags = 1;
        g_scheduler.dequeue(this);
    }
    nucleus_unlock(s);
}

void Thread::terminate_self()
{
    m_flags &= ~0xF0u;
    m_relay = 0;
    if (m_flags == 0)
        g_scheduler.enqueue(this, 1);
}

void Thread::on_exception(int cause, u64 info)
{
    Scheduler *s = &g_scheduler;
    if ((char *)s + 48 == (char *)this)
        core_assert("../src/Core/common/Thread.cc", 611,
                    "a system exception(%d,%08x) is raised in the exception handling daemon",
                    cause, info);
    m_exception = cause;
    m_exception_info = info;
    if (m_flags == 0)
        g_scheduler.dequeue(this);
    m_flags |= 2;
}

void Thread::unblock(Waiter *)
{
    u32 s = nucleus_lock();
    bool waitable = !m_wait_flag && m_weak != 0;
    if (waitable && m_weak->try_lock(&m_weak_record)) {
        nucleus_unlock(s);
        return;
    }
    m_flags &= ~1u;
    if (m_flags == 0)
        g_scheduler.enqueue(this, 1);
    nucleus_unlock(s);
}

thread_request Thread::state()
{
    Thread *cur = current_thread();
    u8 locked = g_scheduler.lock();
    u32 p = cur->m_pending;
    cur->m_pending = 0;
    if (p & 1) {
        if (!locked)
            g_scheduler.unlock();
        return THREAD_TERMINATE;
    }
    if (p & 2) {
        if (!locked)
            g_scheduler.unlock();
        return THREAD_STOP;
    }
    if (!locked)
        g_scheduler.unlock();
    return THREAD_RUN;
}

u8 Thread::set_dispatchable(u8 on)
{
    Thread *cur = current_thread();
    u8 locked = g_scheduler.lock();
    u8 old = cur->m_dispatchable;
    cur->m_dispatchable = on;
    if (!locked)
        g_scheduler.unlock();
    return old;
}

core_result Thread::terminate()
{
    Thread *cur = current_thread();
    u8 locked = g_scheduler.lock();
    if (!(m_flags & 0xF0)) {
        if (!first_run() || (m_flags & 2)) {
            nucleus_lock();
            if (!locked)
                g_scheduler.unlock();
            terminate_result rc = _terminate();
            if (rc == TERMINATE_OK)
                return CORE_OK;
            if (rc == TERMINATE_LOCKED) {
                THREAD_MISUSE(0x1807, "Thread::terminate: The target Thread object holds any Mutex locks.");
                return CORE_MISUSED;
            }
            return CORE_OK;
        }
        if (!m_dispatchable) {
            m_pending |= 1;
            if (!locked)
                g_scheduler.unlock();
            return CORE_OK;
        } else if (cur == this) {
            if (!locked)
                g_scheduler.unlock();
            return CORE_PENDING;
        } else if (m_flags & 1) {
            m_waiting_on->wakeup(m_waiter, 1);
        } else {
            m_pending |= 1;
            if (!locked)
                g_scheduler.unlock();
            return CORE_OK;
        }
    }
    if (!locked)
        g_scheduler.unlock();
    return CORE_OK;
}

core_result Thread::start(RelayPoint *rp)
{
    u8 locked = g_scheduler.lock();
    if (!(m_flags & 0xF0)) {
        if (!locked)
            g_scheduler.unlock();
        THREAD_MISUSE(0x130F, "Thread::start: The target Thread object is not in dormant state.");
        return CORE_MISUSED;
    }
    if (m_flags & 0x20) {
        if (!locked)
            g_scheduler.unlock();
        THREAD_MISUSE(0x130E, "Thread::start: The target Thread object has not been configured.");
        return CORE_MISUSED;
    }
    if (rp != 0 && rp->pending()) {
        if (!locked)
            g_scheduler.unlock();
        THREAD_MISUSE(0x131D, "Thread::start: The specified RelayPoint is used by another Thread object.");
        return CORE_MISUSED;
    }
    u32 s = nucleus_lock();
    m_flags &= ~0xF0u;
    if (m_flags == 0)
        g_scheduler.enqueue(this, 1);
    nucleus_unlock(s);
    m_relay = rp;
    if (rp != 0)
        rp->start();
    if (!locked)
        g_scheduler.unlock();
    return CORE_OK;
}

core_result Thread::configure(ThreadConfig *cfg)
{
    u32 s = nucleus_lock();
    if (!(m_flags & 0xF0)) {
        nucleus_unlock(s);
        THREAD_MISUSE(0x60F, "Thread::configure: The target thread object is not in dormant state.");
        return CORE_MISUSED;
    }
    int rc = apply(cfg);
    if (rc != 0) {
        nucleus_unlock(s);
        if (rc == 9) {
            THREAD_MISUSE_READ(0x609, "Thread::configure: The target Thread object has been configured with invalid argument.");
            return CORE_MISUSED;
        }
        if (rc == 22) {
            THREAD_MISUSE_READ(0x616, "Thread::configure: The target Thread object has been configured as executing user mode, but not been specified.");
            return CORE_MISUSED;
        }
    }
    m_flags &= ~0x20u;
    nucleus_unlock(s);
    return CORE_OK;
}

void Thread::remove_inheritance(InheritRecord *r)
{
    CoreLink *in = &m_inherited;
    CoreLink *first = in->m_next;
    CoreLink *prev = r->m_prev;
    CoreLink *next = r->m_next;
    prev->m_next = next;
    next->m_prev = prev;
    if (first == in->m_next)
        return;
    recompute(m_run_priority);
}

static inline void insert_sorted(CoreLink *head, InheritRecord *r, int prio)
{
    CoreLink *i;
    for (i = head->m_next; i != head; i = i->m_next)
        if (static_cast<InheritRecord *>(i)->m_thread->m_run_priority >= prio)
            break;
    CoreLink *l = r;
    CoreLink *prev = i->m_prev;
    l->m_next = i;
    l->m_prev = prev;
    i->m_prev = l;
    prev->m_next = l;
}

void Thread::update_inheritance(InheritRecord *r)
{
    CoreLink *head = &m_inherited;
    int prio = r->m_thread->m_run_priority;
    for (CoreLink *l = head->m_next; l != head; l = l->m_next) {
        if (static_cast<InheritRecord *>(l)->m_key == r->m_key) {
            CoreLink *prev = l->m_prev;
            CoreLink *next = l->m_next;
            prev->m_next = next;
            next->m_prev = prev;
        }
    }
    insert_sorted(head, r, prio);
    if (static_cast<InheritRecord *>(head->m_next)->m_thread->m_run_priority != m_run_priority)
        recompute(m_run_priority);
}

void Thread::inherit(InheritRecord *r)
{
    CoreLink *head = &m_inherited;
    int prio = r->m_thread->m_run_priority;
    for (CoreLink *l = head->m_next; l != head; l = l->m_next) {
        if (static_cast<InheritRecord *>(l)->m_key == r->m_key) {
            if (static_cast<InheritRecord *>(l)->m_thread->m_run_priority <= prio)
                goto done;
            CoreLink *prev = l->m_prev;
            CoreLink *next = l->m_next;
            prev->m_next = next;
            next->m_prev = prev;
            break;
        }
    }
    insert_sorted(head, r, prio);
    if (prio < m_run_priority)
        recompute(m_run_priority);
    r->m_owner = this;
    return;
done:
    r->m_owner = this;
}

int Thread::setBasePriority(int prio, core_status *st)
{
    bool kernel = (int)m_user >= 0;
    bool test = kernel;
    if (test) {
        int base = g_scheduler.m_base;
        if (-base > prio || (int)g_scheduler.m_levels - base - 2 < prio) {
            THREAD_MISUSE(0x1618, "Thread::setBasePrioriry: The specified prioriry is not in the proper prioriry range.");
            if (st != 0)
                st->set_code(17);
            return m_base_priority;
        }
    }
    u8 locked = g_scheduler.lock();
    int old = m_base_priority;
    m_base_priority = prio;
    if (m_flags & 0xF0)
        m_run_priority = prio;
    else
        recompute(m_run_priority);
    if (!locked)
        g_scheduler.unlock();
    if (st != 0)
        st->set_code(0);
    return old;
}

void Thread::raise_ceiling(int prio)
{
    if (m_ceiling <= prio)
        return;
    int cur = m_run_priority;
    m_ceiling = prio;
    if (prio < cur)
        recompute(cur);
}

void Thread::drop_ceiling()
{
    int c = m_ceiling;
    if (m_ceilings-- == 1 && c != 31) {
        m_ceiling = 31;
        if (m_run_priority == c)
            recompute(m_run_priority);
    }
}

void Thread::release_lock()
{
    int c = m_ceiling;
    if (m_ceilings-- == 1 && c != 31) {
        m_ceiling = 31;
        if (m_run_priority == c)
            recompute(m_run_priority);
    }
    m_lock_count--;
}
