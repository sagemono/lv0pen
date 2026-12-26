#include "lpm_trace.h"
#include "cpu.h"
#include "iosys_sb_epcic.h"

u64 lpm_trace_store::init()
{
    return 0;
}

void lpm_trace_store::start()
{
}

void lpm_trace_store::stop()
{
}

u64 lpm_trace_store::map(lpm_trace_map *req, u64 *out)
{
    *out = 0;
    return 0;
}

lpm_trace_internal::~lpm_trace_internal()
{
}

lpm_trace_setup *lpm_trace_setup_mode(lpm_trace_setup *s, u64 mode)
{
    if (__builtin_expect((bool)(mode & 1), 0))
        s->m_flags.m_once = false;
    else
        s->m_flags.m_once = true;
    if (__builtin_expect((mode & 2) != 0, 0))
        s->m_flags.m_count = true;
    else
        s->m_flags.m_count = false;
    s->m_control = mode & 0xffff000000000000UL;
    return s;
}

void lpm_trace_internal::start()
{
    m_bytes = 0;
    spin_lock::lock g(&m_regs->m_lock);
    __asm__ volatile("" : : : "memory");
    if (__builtin_expect(m_setup.m_flags.m_count, 0))
        m_regs->modify(&g, LPM_REG_PM_CONTROL, 0x20000, 0x20000);
    m_regs->write64(&g, 2, 0);
}

lpm_trace_internal::lpm_trace_internal(const lpm_trace_setup *s, lpm_regs *regs)
    : lpm_trace_store(s, regs)
{
    memset_stub(m_ring, 0, sizeof m_ring);
    memset_stub(m_ring, 0, sizeof m_ring);
}

u64 lpm_trace_internal::init()
{
    memset_stub(m_ring, 0, sizeof m_ring);
    m_size = LPM_TRACE_RING_SIZE;
    m_base = (char *)m_ring;
    return 0;
}

u64 lpm_trace_ddr::init()
{
    m_ddr->update_650(3, 3);
    u32 size = (u32)m_ddr->m_size;
    m_ddr->set_window(0, size, 0);
    m_base = m_ddr->base();
    m_size = size;
    return 0;
}

int lpm_trace_store::copy_out(u64 offset, u64 size, u64 *copied)
{
    if (m_bytes < offset)
        return 6;
    u64 n = std::min(size, m_setup.m_limit);
    if (offset + n > m_bytes)
        n = m_bytes - offset;
    u64 start, pos;
    u64 run = n;
    if (offset + m_start >= m_size) {
        pos = offset + m_start - m_size;
        start = 0;
    } else {
        pos = offset;
        start = m_start;
        if (n + offset + m_start > m_size)
            run = n - (n + offset + m_start - m_size);
    }
    memory_segment *mem = m_setup.m_mem;
    u64 page = 1UL << mem->m_page_shift;
    u64 guest = m_setup.m_addr - mem->m_key;
    page_store *store = mem->m_store;
    u64 left = n;
    while (left != 0) {
        u64 done = n - left;
        u64 at = start + pos;
        u64 g = guest + done;
        u64 in = g % page;
        u64 c = std::min(std::min(left, run), page);
        if (in + c > page)
            c -= in + c - page;
        memcpy_stub((void *)store->real(g), m_base + at + done, c);
        run -= c;
        left -= c;
        if (run == 0 && left != 0) {
            pos = at - m_size;
            start = 0;
            run = left;
        }
    }
    *copied = n;
    return 0;
}

lpm_trace_ddr::lpm_trace_ddr(const lpm_trace_setup *s, lpm_regs *regs)
    : lpm_trace_store(s, regs), m_ddr(g_spider_ddr), m_pos(0),
      m_full(false), m_wrapped(false)
{
}

u64 lpm_trace_ddr::map(lpm_trace_map *req, u64 *out)
{
    u64 shift = req->m_e;
    u64 len = req->m_a;
    u64 from = req->m_b;
    u64 to = req->m_c;
    *out = 0;
    memory_segment *mem = (memory_segment *)req->m_d;
    if (__builtin_expect(!valid_page_shift((int)shift), 0)
        || __builtin_expect((u64)(long)mem->m_page_shift < shift, 0))
        return LPM_MAP_BAD_SHIFT;
    u64 page = 1UL << shift;
    u64 mask = page - 1;
    if (__builtin_expect((from & mask) != 0, 0))
        return LPM_MAP_BAD_ALIGN;
    if (__builtin_expect((len & mask) != 0, 0))
        return LPM_MAP_BAD_LENGTH;
    u64 size = m_size;
    bool bad = __builtin_expect(from >= size, 0) || __builtin_expect(len > size, 0)
        || __builtin_expect(len + from > size, 0);
    if (bad)
        return LPM_MAP_BAD_RANGE;
    if (__builtin_expect(len == 0, 0))
        return 0;
    u64 pages = len / page;
    u64 g = to - mem->m_key;
    xdr_segment *x = (xdr_segment *)std::malloc(pages * sizeof(xdr_segment));
    if (__builtin_expect(x == 0, 0))
        return 1;
    page_store *store = mem->m_store;
    xdr_segment *p = x;
    for (u64 i = 0; i < pages; i++) {
        u64 real = store->real(g + i * page);
        if (__builtin_expect((real & mask) != 0, 0)) {
            std::free(x);
            return LPM_MAP_BAD_ALIGN;
        }
        p->addr = real;
        p->next = 0;
        p->size = page;
        if (__builtin_expect(i != 0, 0))
            p[-1].next = p;
        p++;
    }
    char *base = m_ddr->base();
    sdmac_transfer_wait(x, (u32)(u64)(base + from), (u32)len, shift);
    *out = len;
    std::free(x);
    return 0;
}

void lpm_trace_ddr::start()
{
    u64 size = m_size;
    bool count = m_setup.m_flags.m_count;
    if (m_setup.m_flags.m_once) {
        m_ddr->set_window(0, (u32)size, count);
        m_wrapped = false;
    } else {
        if (m_full)
            return;
        u64 len = size;
        if (!count)
            len = size - m_bytes;
        m_ddr->set_window((u32)m_pos, (u32)(len - 16), count);
    }
    if (count)
        m_ddr->set_620(1);
    m_bytes = 0;
    u32 st = m_ddr->get_640();
    if (__builtin_expect(st != 0, 0))
        m_ddr->set_640(st);
    *(volatile u64 *)((char *)m_regs->m_mmio + 0x511448) |= 0x8000000000000000UL;
    {
        spin_lock::lock g(&m_regs->m_lock);
        m_regs->write64(&g, 3, m_setup.m_control);
    }
    m_ddr->update_600(15, 15);
}

void lpm_trace_internal::stop()
{
    u64 st;
    {
        spin_lock::lock g(&m_regs->m_lock);
        st = m_regs->read64(&g, 2);
    }
    union {
        u64 word;
        struct {
            u64 : 20;
            u64 overflow : 1;
            u64 empty : 1;
            u64 count : 10;
            u64 : 32;
        } f;
    } status;
    status.word = st;
    u64 n = 0;
    bool counted = !status.f.empty;
    if (counted)
        n = status.f.count;
    if (__builtin_expect(status.f.overflow != 0, 0))
        n = 1024;
    if (n != 0) {
        u64 *w = m_ring;
        for (u64 i = 0; i < n; i++) {
            u64 a, b;
            {
                spin_lock::lock g(&m_regs->m_lock);
                a = m_regs->read64(&g, 0);
                b = m_regs->read64(&g, 1);
            }
            w += 2;
            w[-2] = a;
            w[-1] = b;
        }
    }
    m_bytes = n * 16;
}

lpm_trace_ddr::~lpm_trace_ddr()
{
}

void lpm_trace_ddr::stop()
{
    if (m_full)
        return;
    if (m_setup.m_flags.m_count) {
        u32 st = m_ddr->get_640();
        if (st & 1) {
            m_wrapped = true;
            m_ddr->set_640(st);
        }
        m_ddr->set_620(0);
    }
    m_ddr->update_600(0, 1);
    *(volatile u64 *)((char *)m_regs->m_mmio + 0x511448) &= ~0x8000000000000000UL;
    u64 pos = m_ddr->get_630();
    if (pos > m_size)
        m_bytes = m_size;
    else
        m_bytes = pos;
    pos = m_ddr->get_630();
    u64 size = m_size;
    if (!m_setup.m_flags.m_once && pos == size)
        m_full = true;
    m_pos = pos % size;
    if (m_wrapped) {
        m_bytes = size;
        m_start = m_pos;
    }
    u32 st = m_ddr->get_640();
    if (st != 0)
        m_ddr->set_640(st);
}
