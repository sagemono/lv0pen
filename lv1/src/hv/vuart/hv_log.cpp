#define SPIN_LOCK_LATE_LOCK
#include "vuart_sys.h"
#include "loader_param.h"
#include "logger.h"

console_vuart_port::~console_vuart_port()
{
}

console_vuart_port::console_vuart_port(u64 *status, u64 size)
    : vuart_port(status, size)
{
}

struct hv_log_entry {
    u64 stamp;
    u64 value[4];
};

class hv_log {
public:
    spin_lock m_lock;
    hv_log_entry *m_base;
    hv_log_entry *m_end;
    hv_log_entry *m_write;
    hv_log_entry *m_read;
    u64 m_size;

    int read(hv_log_entry *e, u64 size);
    void write(u8 kind, u8 code, u64 a, u64 b, u64 c, u64 d);
};

hv_log *g_hv_log;

spin_lock g_rtc_lock;

int hv_log::read(hv_log_entry *e, u64 size)
{
    spin_lock::lock g(&m_lock);
    int r = 9;
    if (__builtin_expect(size == 40, 1)) {
        hv_log_entry *p = m_read;
        r = -6;
        if (__builtin_expect(m_write != p, 1)) {
            hv_log_entry *next = p + 1;
            if (__builtin_expect(next >= m_end, 0))
                next = m_base;
            r = 0;
            m_read = next;
            u64 *d = (u64 *)e, *s = (u64 *)p;
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            d[3] = s[3];
            d[4] = s[4];
        }
    }
    return r;
}

static inline void dcbf(void *p)
{
    __asm__ volatile("dcbf 0,%0" : : "r"(p) : "memory");
}

class log_lock : public spin_lock::lock {
public:
    log_lock(spin_lock *l)
    {
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
        m_lock = l;
        m_held = true;
    }
};

void hv_log::write(u8 kind, u8 code, u64 a, u64 b, u64 c, u64 d)
{
    log_lock g(&m_lock);
    hv_log_entry *p = m_write;
    hv_log_entry *end = m_end;
    hv_log_entry *next = p + 1;
    hv_log_entry *base = m_base;
    hv_log_entry *read = m_read;
    if (__builtin_expect(next >= end, 0))
        next = base;
    m_write = next;
    if (__builtin_expect(next == read, 1)) {
        hv_log_entry *r = read + 1;
        if (__builtin_expect(r >= end, 0))
            r = base;
        m_read = r;
    }
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    p->value[0] = a;
    p->stamp = (tb & ~0xFFFFUL) | ((kind << 8) & 0xFF00) | code;
    p->value[1] = b;
    p->value[2] = c;
    p->value[3] = d;
    dcbf(p);
    dcbf((char *)p + sizeof(hv_log_entry));
}

void hv_log_init()
{
    u64 n = 0;
    loader_param_get(loader_params(), "sys.hvlog.size", &n);
    if (n == 0)
        return;
    hv_log *l = new (std::nothrow) hv_log;
    if (l != 0) {
        l->m_read = 0;
        l->m_lock.m_word = 0;
        u64 size = 40 * n;
        l->m_base = 0;
        l->m_end = 0;
        l->m_write = 0;
        l->m_size = size;
        hv_log_entry *b = (hv_log_entry *)std::malloc(size);
        l->m_base = b;
        if (b != 0) {
            memset_stub(b, 0, l->m_size);
            b = l->m_base;
            l->m_write = b;
            l->m_end = (hv_log_entry *)((char *)b + size);
            l->m_read = b;
            g_hv_log = l;
            return;
        }
    }
    abend_memory_shortage();
}
