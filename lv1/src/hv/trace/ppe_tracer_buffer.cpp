#define PPE_TRACER_UNIT
#include "ppe_tracer.h"
#include "addr_pair.h"
#include "memory_region.h"
#include "cpu.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

#define TRACE_BAD_BUFFER        0xDA1F64B37A7B7A01UL
#define TRACE_UNALIGNED         0xDA1F64B37A7B7A02UL
#define TRACE_TOO_SMALL         0xDA1F64B37A7B7A03UL

long read_pm_counters(u64 select, u32 *values);

extern const u8 g_pm_counter_numbers[64];

static inline u64 time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}

tracer_config *tracer_config::set_flags(u64 flags)
{
    if (__builtin_expect((bool)(flags & 1), 0))
        sample_regs = 1;
    else
        sample_regs = 0;
    if (__builtin_expect(flags & 2, 0))
        any_state = 1;
    else
        any_state = 0;
    if (__builtin_expect(flags & (1UL << 40), 0))
        stop_when_full = 1;
    else
        stop_when_full = 0;
    if (__builtin_expect(flags & (1UL << 41), 0))
        with_status = 1;
    else
        with_status = 0;
    counters = (flags >> 2) & 0x3FFFFFFFFFUL;
    return this;
}

bool tracer_buffer::record(u64 *frame)
{
    u64 kind = frame[2];
    u64 status = frame[5];
    u64 msr = frame[3];
    if (__builtin_expect((msr & 0x4000) == 0 && !m_config.any_state, 0)) {
        kind = 1;
        status = 1;
    }
    if (__builtin_expect((msr & (1UL << 60)) != 0, 0)) {
        kind = 3;
        status = 3;
    }
    tracer_config *c = &m_config;
    u32 *rec = (u32 *)(m_page + m_offset);
    rec[0] = c->tag;
    rec[1] = time_base();
    *(u64 *)(rec + 2) = kind;
    u32 *p = rec + 4;
    if (c->sample_regs) {
        char *regs = m_config.regs;
        p[0] = *(u32 *)(regs + 0x509418);
        p[1] = *(u32 *)(regs + 0x509420);
        p[2] = *(u32 *)(regs + 0x509428);
        p[3] = *(u32 *)(regs + 0x509430);
        p += 4;
    }
    u64 n = 0;
    u64 off = 0;
    if (c->counters != 0) {
        u32 values[64];
        memset_stub(values, 0, 256);
        if (__builtin_expect(read_pm_counters(m_counter_bits, values) != 0, 0))
            m_overflow = 1;
        u64 m = c->counters;
        n = 0;
        u32 *q = p;
        while (m != 0) {
            int bit = 63 - cntlzd(m & -m);
            m &= m - 1;
            n++;
            *q++ = values[bit];
        }
        off = n * 4;
    }
    if (c->with_status)
        *(u64 *)((char *)p + off) = status;
    return true;
}

bool tracer_buffer::sample(u64 *frame)
{
    spin_lock::lock g(&m_lock);
    bool full = m_count * m_record_size >= m_config.size;
    if ((m_config.stop_when_full & full) != 0)
        return false;
    bool r;
    if ((u64 *)m_config.context == frame)
        r = record(frame);
    else {
        u32 *rec = (u32 *)(m_page + m_offset);
        rec[0] = m_config.tag;
        rec[1] = time_base();
        *(u64 *)(rec + 2) = 2;
        u32 *p = rec + 4;
        if (m_config.sample_regs) {
            p[3] = 0;
            p[1] = 0;
            p[2] = 0;
            p[0] = 0;
            p = rec + 8;
        }
        r = true;
        if (m_config.with_status)
            *(u64 *)&p[m_counter_count] = 2;
    }
    if (r) {
        u64 size = m_record_size;
        u64 count = m_count + 1;
        m_count = count;
        m_offset += size;
        u64 pos = count * size % m_config.size;
        if (pos == 0) {
            m_offset = 0;
            m_page = m_segment->m_store->real(m_start);
        } else {
            pos += m_start;
            if (pos % m_page_size == 0) {
                m_offset = 0;
                m_page = m_segment->m_store->real(pos);
            }
        }
    }
    return r;
}

static inline void unlock(spin_lock::guard &g)
{
    __asm__ volatile("lwsync" ::: "memory");
    g.m_lock->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr) : "memory");
}

static inline void relock(spin_lock::guard &g)
{
retry:
    if (__builtin_expect(spin_lock::disable_and_swap(&g.m_lock->m_word) != 0, 0)) {
        __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr));
        __asm__ volatile("mr 1,1");
        while (__builtin_expect(g.m_lock->m_word != 0, 0))
            ;
        __asm__ volatile("mr 2,2");
        goto retry;
    }
}

void tracer_buffer::release_segment()
{
    memory_segment **seg = &m_segment;
    memory_segment *s = *seg;
    if (__builtin_expect(s == 0, 1))
        return;
    spin_lock::guard g(&s->m_lock);
    while (s->m_done < s->m_end) {
        unlock(g);
        s->settle(s->m_end);
        relock(g);
    }
    (*seg)->remove_user();
    memory_segment *old = *seg;
    *seg = 0;
    if (old != 0)
        old->release();
}

tracer_buffer::~tracer_buffer()
{
    release_segment();
    if (m_segment != 0)
        m_segment->release();
}

tracer_buffer::tracer_buffer(u64 *status, tracer_config *c)
{
    m_config = *c;
    m_lock.m_word = 0;
    m_count = 0;
    m_record_size = 16;
    m_page = 0;
    m_offset = 0;
    m_counter_bits = 0;
    m_overflow = 0;
    m_counter_count = 0;
    m_start = 0;
    m_page_size = 0;
    m_segment = 0;
    if ((m_config.buffer & ((1UL << l2_line_shift()) - 1)) != 0) {
        *status = TRACE_UNALIGNED;
        return;
    }
    memory_segment *s;
    if (m_config.buffer > 0x3FFFFFFFFFFFFFFFUL
        || (s = (memory_segment *)segments_of(m_config.lpar)->get_containing(m_config.buffer, false)) == 0
        || s->m_class_name != g_memory_segment_kind || (s->m_flags & 1) != 0
        || s->m_size < m_config.size) {
        *status = TRACE_BAD_BUFFER;
        return;
    }
    m_start = m_config.buffer - s->m_key;
    {
        spin_lock::lock g(&s->m_lock);
        while (s->m_done < s->m_end) {
            g.release();
            s->settle(s->m_end);
            g.acquire();
        }
        if (!s->accessible(m_config.lpar) || s->real_address(m_config.lpar, m_start, &m_page) != 0) {
            *status = TRACE_BAD_BUFFER;
            return;
        }
    }
    s->add_ref();
    memory_segment *old = m_segment;
    m_segment = s;
    if (old != 0)
        old->release();
    {
        memory_segment *t = m_segment;
        spin_lock::lock g(&t->m_lock);
        while (t->m_done < t->m_end) {
            g.release();
            t->settle(t->m_end);
            g.acquire();
        }
        t->add_user();
    }
    m_page_size = 1UL << s->m_page_shift;
    u64 size = m_record_size;
    if (m_config.sample_regs) {
        size += 16;
        m_record_size = size;
    }
    for (u64 m = m_config.counters; m != 0; m &= m - 1) {
        int bit = 63 - cntlzd(m & -m);
        m_counter_count++;
        m_counter_bits |= 1UL << g_pm_counter_numbers[bit];
    }
    size += 4 * m_counter_count;
    m_record_size = size;
    if (m_config.with_status) {
        size += 8;
        m_record_size = size;
    }
    if (m_config.size < size)
        *status = TRACE_TOO_SMALL;
    else {
        m_config.size = size * (m_config.size / size);
        *status = 0;
    }
}
