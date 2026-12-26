#include "memory_region.h"
#include "htab_segment.h"
#include "event_port.h"
#include "ref.h"
#include "cellos_std.h"
#include "addr_pair.h"
#include "vas.h"

#define LV1_ILLEGAL_PARAMETER   (-17)
#define LV1_DENIED_BY_POLICY    (-8)

#define SEGMENT_GOING           0x997997D2B58E3C01UL

class segment_lock {
public:
    spin_lock *m_lock;
    u32 m_msr;
    bool m_held;

    static void take(spin_lock *l, u32 msr)
    {
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    segment_lock(spin_lock *l)
    {
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
        take(l, msr);
        m_lock = l;
        m_held = true;
        __asm__("" : : "m"(*this));
    }
    ~segment_lock()
    {
        __asm__("" : "+m"(*this));
        if (__builtin_expect(m_held, 1))
            release_internal();
    }
    void release_internal()
    {
        spin_lock *l = m_lock;
        u32 msr = m_msr;
        __asm__ volatile("lwsync" ::: "memory");
        l->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
    }
    void release()
    {
        release_internal();
        m_held = false;
        __asm__("" : "+m"(*this));
    }
    void release_early()
    {
        spin_lock *l = m_lock;
        u32 msr = m_msr;
        __asm__ volatile("lwsync" ::: "memory");
        l->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
        m_held = false;
        __asm__("" : "+m"(*this));
    }
    void acquire()
    {
        take(m_lock, m_msr);
        m_held = true;
    }
};

void lv1_unmap_htab(hvcall_frame *f)
{
    u64 address = f->in[0];
    segment_map *m = segments_of(t_partition);
    if (address > 0x3FFFFFFFFFFFFFFFUL) {
        f->out[0] = LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
        return;
    }
    memory_region *s = (memory_region *)m->get(address, false);
    if (__builtin_expect(s == 0, 0)) {
        f->out[0] = LV1_STATUS(1, LV1_NO_ENTRY);
        return;
    }
    if (__builtin_expect(s->m_class_name != g_htab_segment_kind, 0)) {
        f->out[0] = LV1_STATUS(1, LV1_DENIED_BY_POLICY);
        return;
    }
    u64 *st = &f->out[0];
    segment_lock g(&s->m_lock);
    memory_region *ref = s;
    while (__builtin_expect(s->m_done < s->m_end, 1)) {
        g.release();
        s->settle(s->m_end);
        g.acquire();
    }
    u64 r = s->release_by((region_guard *)&ref);
    if (r == 7 || r == SEGMENT_GOING) {
        g.release_early();
        *st = LV1_STATUS(1, LV1_NO_ENTRY);
    } else if (r == 0) {
        *st = r;
        return;
    } else
        *st = LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

static inline vas *as_vas(lpar_object *o)
{
    if (o != 0 && o->m_class == g_memory_region_class)
        return (vas *)o;
    return 0;
}

void lv1_map_htab(hvcall_frame *f)
{
    u64 id = f->in[0];
    u64 *st = &f->out[0];
    lpar *p = t_partition;
    vas *r = id == 0 ? current_vas() : as_vas(find_object(id));
    int null = r == 0;
    bool ok = false;
    if (!__builtin_expect(null, 0))
        ok = r->is_mappable();
    if (!ok || __builtin_expect(null, 0)) {
        *st = LV1_STATUS(1, LV1_NO_ENTRY);
        return;
    }
    u64 status = 0;
    htab_segment *h = new (std::nothrow) htab_segment(&status, p, r);
    if (h == 0 || status != 0) {
        *st = LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
        return;
    }
    segments_of(p)->set(h->m_key, h);
    f->out[1] = h->m_key;
    *st = status;
}
