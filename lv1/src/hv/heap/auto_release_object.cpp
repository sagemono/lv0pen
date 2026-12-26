#include "ref.h"

static inline u32 atomic_add(u32 *p, int d)
{
    u32 old, t;
    __asm__ volatile("1: lwarx %0,0,%2\n\tadd %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(p), "r"(d) : "cr0", "memory");
    return old;
}

static inline u64 time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}

static inline void push(auto_release_object **head, auto_release_object *first, auto_release_object *last)
{
    auto_release_object *old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tstd %0,0(%2)\n\tlwsync\n\tstdcx. %3,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"(head), "b"(&last->m_next), "r"(first) : "cr0", "memory");
}

static inline void push(auto_release_object **head, auto_release_object *o)
{
    push(head, o, o);
}

static inline u32 clear_flags(u32 *p)
{
    u32 w;
    __asm__ volatile("1: lwarx %0,0,%1\n\tand %0,%0,%2\n\tcmpwi %0,0\n\tbeq+ 2f\n\tstwcx. %0,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(w) : "r"(p), "r"(-4) : "cr0", "memory");
    return w;
}

static inline void atomic_or(u32 *p, u32 bits)
{
    u32 old, t;
    __asm__ volatile("1: lwarx %0,0,%2\n\tor %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(t) : "r"(p), "r"(bits) : "cr0", "memory");
}

release_pool *g_release_pools;

release_pool::release_pool()
    : m_head(0), m_next(g_release_pools)
{
    g_release_pools = this;
}

void auto_release_object::add_ref()
{
    u32 old = atomic_add(&m_count, 4);
    if (__builtin_expect((old & ~3) != 0, 1))
        return;
    m_released = 0x7FFFFFFFFFFFFFFFUL;
}

void auto_release_object::attach(weak_ref *w)
{
    spin_lock::holder guard(&m_lock);
    list_link *head = &m_weak;
    list_link *last = head->prev;
    w->next = head;
    w->prev = last;
    w->owner = this;
    head->prev = w;
    last->next = w;
}

auto_release_object::~auto_release_object()
{
}

auto_release_object::auto_release_object(auto_release_object **pool)
    : m_count(1), m_lock(), m_weak(), m_released(time_base()), m_next(0)
{
    push(pool, this);
}

void auto_release_object::release()
{
    u32 old = atomic_add(&m_count, -4);
    if (__builtin_expect((old & ~3) != 4, 1))
        return;
    m_released = time_base();
    if (__builtin_expect(old != 4, 0))
        return;
    push((auto_release_object **)m_next, this);
}

auto_release_object::auto_release_object()
    : m_count(1), m_lock(), m_weak(), m_released(time_base()), m_next(0)
{
    list_link *head = &m_weak;
    head->next = head;
    head->prev = head;
    __asm__ volatile("lwsync" ::: "memory");
    push(t_release_pool, this);
}

void auto_release_object::detach(weak_ref *w)
{
    spin_lock::holder guard(&m_lock);
    list_link *prev = w->prev;
    w->owner = 0;
    list_link *next = w->next;
    next->prev = prev;
    prev->next = next;
}

long reclaim(auto_release_object **pool, long before)
{
    long latest = 0;
    auto_release_object *kept = 0;
    auto_release_object *last = 0;
    do {
        auto_release_object *next;
        for (auto_release_object *o = swap_pointer(pool, (auto_release_object *)0); o != 0; o = next) {
            long released = o->m_released;
            next = o->m_next;
            if (released < before) {
                if ((o->m_count & 2) == 0) {
                    spin_lock::lock g(&o->m_lock);
                    list_link *l = o->m_weak.next;
                    list_link *head = &o->m_weak;
                    if (__builtin_expect(l != head, 0)) {
                        do {
                            static_cast<weak_ref *>(l)->owner = 0;
                            l = l->next;
                        } while (l != head);
                        goto cleared;
                    }
                }
                delete o;
                continue;
            cleared:
                atomic_or(&o->m_count, 2);
                released = o->m_released = time_base();
            } else {
                o->m_next = (auto_release_object *)pool;
                if (clear_flags(&o->m_count) != 0)
                    continue;
            }
            if (latest < released)
                latest = released;
            if (__builtin_expect(kept == 0, 0))
                kept = o;
            else
                last->m_next = o;
            last = o;
        }
    } while (__builtin_expect(*pool != 0, 0));
    if (kept != 0)
        push(pool, kept, last);
    return latest;
}

static inline long oldest_epoch()
{
    release_epoch *e = g_release_epochs;
    long oldest = e->m_oldest;
    for (; __builtin_expect(e != 0, 1); e = e->m_next)
        if (oldest > e->m_oldest)
            oldest = e->m_oldest;
    return oldest;
}

long reclaim_pool(auto_release_object **pool)
{
    return reclaim(pool, oldest_epoch());
}

long reclaim_all()
{
    long oldest = oldest_epoch();
    long latest = 0;
    for (release_pool *p = g_release_pools; p != 0; p = p->m_next) {
        long l = reclaim(&p->m_head, oldest);
        if (latest < l)
            latest = l;
    }
    return latest;
}
