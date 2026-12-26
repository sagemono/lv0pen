#include "rsx_driver.h"
#include "event_port.h"
#include "memory_region.h"
#include "addr_pair.h"
#include "spin_lock.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define RSX_FILE "object/vfb.cc"

class vfb_region {
public:
    virtual void v0();
    virtual void v1();
    virtual bool accessible(void *p);
    virtual void v3();
    virtual void v4();
    virtual long translate(void *p, u64 offset, u64 *real);

    char pad8[0x38 - 8];
    spin_lock m_lock;
    char pad3c[0x48 - 0x3C];
    const char *m_class;
    u64 m_base;
    u64 m_size;
    u64 m_flags;
    u64 m_end;
    u64 m_done;
    char pad78[0xA0 - 0x78];
    int m_page_shift;

    void settle(u64 target);
    void add_user();
    void remove_user();
};
extern const char g_lpar_memory_class[];

extern const u32 vfb_program[47];

void sub_2152D0(rsx_context *c, u32 put, u32 get, int wait);
u32 sw_class_slot(void *o) __asm__("_ZN8sw_class4slotEv");

class vfb_lock {
public:
    spin_lock *m_lock;
    u32 m_msr;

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
    vfb_lock(spin_lock *l) : m_lock(l)
    {
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
        take(l, msr);
    }
    ~vfb_lock() { release(); }
    void release()
    {
        __asm__ volatile("lwsync" ::: "memory");
        m_lock->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr) : "memory");
    }
    void acquire() { take(m_lock, m_msr); }
};

rsx_vfb::rsx_vfb()
{
    m_active = false;
    m_address = 0;
    m_buffer = 0;
    m_offset = 0;
    m_put = 0;
    m_region = 0;
    m_r28 = 0;
    m_context = 0;
    m_control = 0;
}

segment_map *partition_segments(lpar *p)
{
    return segments_of(p);
}

long rsx_vfb::detach()
{
    if (m_region != 0) {
        m_region->remove_user();
        m_region = 0;
    }
    m_active = false;
    return 0;
}

void destroy_segment_map(lpar *p)
{
    segments_of(p)->~segment_map();
}

void construct_segment_map(u64 *status, lpar *p)
{
    new (segments_of(p)) segment_map(status, p);
}

struct vfb_control {
    u32 put;
    u32 get;
};

long rsx_vfb::wait(u64)
{
    if (!m_active)
        return 0xFFFFFFF5L;
    __asm__ volatile("mr 1,1");
    volatile vfb_control *c = (volatile vfb_control *)m_control;
    for (u32 n = 100002; c->get != c->put; )
        if (--n == 0) {
            __asm__ volatile("mr 2,2");
            return 0xFFFFFFE8L;
        }
    __asm__ volatile("mr 2,2");
    rsx_get_device()->m_graph->wait_idle();
    return 0;
}

void rsx_vfb::release()
{
    if (m_active) {
        if (m_region != 0) {
            m_region->remove_user();
            m_region = 0;
        }
        m_active = false;
    }
}

long rsx_vfb::blit(u32 src, u32 dst, u64 size, u64 pitch)
{
    if (!m_active)
        return 0xFFFFFFF5L;
    u32 width = size & 0xFFFF;
    u32 height = (size >> 32) & 0xFFFF;
    u32 src_pitch = pitch;
    u32 dst_pitch = pitch;
    sub_2152D0(m_context, (u32)m_offset, (u32)m_offset, 0);
    u32 *p = (u32 *)m_buffer;
    p[0] = 0x4C184;
    p[1] = 0xFEED0001;
    p[2] = 0x4C198;
    p[3] = 0x313371C3;
    if (pitch >> 32) {
        if ((src & 0x3F) || (pitch & 0x3F))
            return 0xFFFFFFE9L;
        if ((u32)pitch > 0xFFFF)
            return 0xFFFFFFF1L;
        dst_pitch = pitch >> 32;
        if (dst_pitch > 0xFFFF)
            return 0xFFFFFFF1L;
    }
    p[4] = 0x46300;
    p[5] = 10;
    u32 *q = p + 6;
    for (u32 y = 0; y < width; ) {
        u32 ytile = y & ~0x3FF;
        u32 yend = width > ytile + 1024 ? ytile + 1024 : width;
        for (u32 x = 0; x < height; ) {
            u32 xtile = x & ~0x3FF;
            u32 xend = height > xtile + 1024 ? xtile + 1024 : height;
            u32 w = xend - x;
            u32 w2 = w > 15 ? (w + 1) & ~1 : 16;
            if ((u64)((char *)q - (char *)p) > 0x1FFFCC)
                return 0xFFFFFFF0L;
            u32 point = ((x - xtile) << 16) | (y - ytile);
            u32 dims = w | ((yend - y) << 16);
            q[0] = 0x4630C;
            q[1] = src_pitch * ytile + src + 4 * xtile;
            q[2] = 0x46304;
            q[3] = src_pitch | (src_pitch << 16);
            q[4] = 0x24C2FC;
            q[5] = 1;
            q[6] = 3;
            q[7] = 3;
            q[8] = point;
            q[9] = dims;
            q[10] = point;
            q[11] = dims;
            q[12] = 0x100000;
            q[13] = 0x100000;
            q[14] = 0x10C400;
            q[15] = w2 | ((yend - y) << 16);
            q[16] = dst_pitch | 0x20000;
            q[17] = dst_pitch * y + dst + 4 * x;
            q[18] = 0;
            q += 19;
            x = xend;
        }
        y = yend;
    }
    u32 put = ((char *)q + 8 - (char *)p) | (u32)m_offset;
    q[0] = 0x40110;
    q[1] = 0;
    m_put = put;
    m_control[0] = put;
    if ((size >> 16) & 0xFFFF) {
        volatile u32 *c = m_control;
        for (u32 n = 100002; c[1] != c[0]; )
            if (--n == 0)
                return 0xFFFFFFE8L;
        rsx_get_device()->m_graph->wait_idle();
    }
    return 0;
}

long rsx_vfb::map(rsx_context *c, u64 address, u64 size, u64 offset)
{
    if (size <= 0x1FFFFF)
        return 0xFFFFFFEFL;
    if (m_active)
        return 0xFFFFFFF7L;
    lpar *p = t_partition;
    vfb_region *r = (vfb_region *)segments_of(p)->get_containing(address, false);
    if (r == 0)
        return 0xFFFFFFFAL;
    if (r->m_class != g_lpar_memory_class || (r->m_flags & 1) ||
        r->m_size < address + 0x200000 - r->m_base)
        return 0xFFFFFFFBL;
    long rc;
    u64 real = 0;
    {
        vfb_lock g(&r->m_lock);
        while (r->m_done < r->m_end) {
            g.release();
            r->settle(r->m_end);
            g.acquire();
        }
        if (!r->accessible(p))
            return 0xFFFFFFFAL;
        rc = r->translate(p, address - r->m_base, &real);
        if (rc != 0) {
            if (rc == (long)0x997997D2B58E3C01UL)
                return 0xFFFFFFFAL;
            RSX_ASSERT(rc == (long)0x997997D2B58E3C03UL, 122);
            return 0xFFFFFFFBL;
        }
        u64 page = 1U << r->m_page_shift;
        for (u64 off = 0, end = page; end - page <= 0x1FFFFF; off += page, end += page) {
            u64 t;
            rc = r->translate(p, address + off - r->m_base, &t);
            if (rc != 0)
                return rc;
            if (real + off != t)
                return 0xFFFFFFE9L;
        }
    }
    m_address = address;
    m_region = r;
    m_buffer = real;
    m_offset = offset;
    m_context = c;
    r->add_user();
    for (int i = 0; i < 47; i++)
        ((u32 *)real)[i] = vfb_program[i];
    __asm__ volatile("sync" ::: "memory");
    sub_2152D0(c, offset, offset, 0);
    u32 slot = sw_class_slot(*(void **)((char *)c + 448));
    u64 user = rsx_get_device()->m_bus->regs_base();
    volatile u32 *ctrl = (volatile u32 *)(user + 0xC00040 + (slot << 12));
    ctrl[0] = (u32)m_offset | 0xBC;
    m_control = ctrl;
    for (u32 n = 1000002; ctrl[0] != ctrl[1]; )
        if (--n == 0)
            break;
    m_active = true;
    return rc;
}
