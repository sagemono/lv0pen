#include "irq_mask.h"

struct NucleusLock {
    u32 m_state;
    NucleusLock();
    ~NucleusLock();
};

void set_interrupt_mask_kernel(u64 *mask);
void get_pending_kernel(u64 *pending);
void raise_plug_line_kernel(long prio);
u32 lowest_bit(u64 v);
void arm_timer_queue();

bool g_irq0_active;
u64 g_irq_mask_out;
u64 g_irq_level_filter;

int irq_mask::group_of(int irq)
{
    return m_group[irq];
}

void irq_mask::raise(int irq)
{
    m_active |= 1UL << irq;
    m_active_prio |= 1UL << (63 - m_prio[irq]);
    u64 mask = m_by_level[m_group[irq]];
    m_prio_mask = mask;
    m_effective = mask & (m_enabled & m_level_mask);
    if (irq == 0) {
        g_irq0_active = true;
        return;
    }
    g_irq_mask_out = m_effective & ~1UL;
    set_interrupt_mask_kernel(&g_irq_mask_out);
}

void irq_mask::lower(int irq)
{
    u64 bit = 1UL << irq;
    m_active &= ~bit;
    u64 active = m_active_prio & ~(1UL << (63 - m_prio[irq]));
    m_active_prio = active;
    u64 mask = -1;
    if (active != 0)
        mask = m_by_prio[63 - lowest_bit(active)];
    m_prio_mask = mask;
    u64 eff = mask & ((bit | m_level_mask) & m_enabled);
    m_effective = eff;
    if (irq == 0) {
        g_irq0_active = false;
        return;
    }
    g_irq_mask_out = eff & ~1UL;
    set_interrupt_mask_kernel(&g_irq_mask_out);
    raise_plug_line_kernel(63 - irq);
}

int irq_mask::pending()
{
    int thread;
    __asm__ volatile("mfsprg0 %0" : "=r"(thread));
    int r = -(thread != 10);
    if (thread != 6)
        return r;
    u64 p[4];
    get_pending_kernel(p);
    u64 live = (p[0] & m_enabled) & (m_level_mask & m_prio_mask);
    signed char *s = &m_order[63];
    for (int i = 64; i != 0; i--) {
        r = *s--;
        if ((live >> r) & 1)
            return r;
    }
    return -1;
}

int irq_mask::set_level(int level)
{
    NucleusLock g;
    u64 old = m_effective;
    int prev = m_level;
    m_level = level;
    u64 mask = m_by_level[level];
    u64 eff = mask & (m_enabled & m_prio_mask);
    m_level_mask = mask;
    m_effective = eff;
    if (level > 30 || g_irq0_active)
        g_irq_level_filter = ~0x8000UL;
    else
        g_irq_level_filter = -1;
    if ((old & ~1UL) != (eff & ~1UL)) {
        g_irq_mask_out = eff & ~1UL;
        set_interrupt_mask_kernel(&g_irq_mask_out);
    }
    return prev;
}

u64 irq_mask::set_enabled(u64 bits, u64 value)
{
    NucleusLock g;
    u64 old = m_enabled;
    u64 en = (old & ~bits) | (bits & value);
    u64 eff = en & (m_level_mask & m_prio_mask);
    m_enabled = en;
    m_effective = eff;
    if (bits & ~1UL) {
        g_irq_mask_out = eff & ~1UL;
        set_interrupt_mask_kernel(&g_irq_mask_out);
    }
    return old;
}

static inline void park_decrementer()
{
    __asm__ volatile("lis 10,0x7fff\n\tori 10,10,0xffff\n\tmtdec 10" : : : "r10");
}

static inline u64 timebase()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while ((u32)tb == 0);
    return tb;
}

u64 decrementer::read_tb()
{
    return timebase();
}

void decrementer::disarm()
{
    NucleusLock g;
    m_deadline = -1;
}

void decrementer::arm(u64 deadline)
{
    NucleusLock g;
    u64 now = timebase();
    m_deadline = deadline;
    if (now + 0x80000000UL <= deadline)
        return;
    m_armed = deadline;
    u64 dec = 50;
    if (now < deadline) {
        dec = deadline - now;
        if (dec > 0x80000000UL)
            dec = 0x80000000UL;
    }
    __asm__ volatile("mtdec %0" : : "r"(dec));
}

void decrementer::expire()
{
    u64 armed = m_armed;
    m_armed = armed + 0x80000000UL;
    park_decrementer();
    if (m_deadline > armed)
        return;
    arm_timer_queue();
}

irq_mask::irq_mask()
{
    m_effective = 0;
    m_level = 0;
    m_enabled = 0;
    m_level_mask = -1;
    m_prio_mask = -1;
    m_active = 0;
    m_active_prio = 0;
    g_irq_mask = this;
    ux_memset(&g_irq_mask_out, 0, 32);
}

void irq_mask::set_levels(const int *level)
{
    signed char key[64];
    for (int i = 0; i < 64; i++) {
        m_group[i] = level[i];
        key[i] = level[i];
        m_order[i] = i;
    }
    for (int i = 0; i < 63; i++) {
        for (int j = i + 1; j < 64; j++) {
            signed char a = key[i];
            signed char b = key[j];
            if (a > b) {
                signed char oj = m_order[j];
                signed char oi = m_order[i];
                key[i] = b;
                key[j] = a;
                m_order[i] = oj;
                m_order[j] = oi;
            }
        }
    }
    for (int i = 0; i < 64; i++)
        m_prio[m_order[i]] = i;

    u64 mask = -1;
    int lvl = 0;
    int first = 0;
    for (int k = 0; k < 64; k++) {
        signed char src = m_order[k];
        if (m_group[src] > lvl) {
            m_by_level[lvl] = mask;
            if (first < k) {
                for (int j = first; j < k; j++)
                    m_by_prio[j] = mask;
                first = k;
            }
            lvl = m_group[src];
        }
        mask &= ~(1UL << src);
    }
    for (int l = lvl; l < 32; l++)
        m_by_level[l] = mask;
    for (int j = first; j < 64; j++)
        m_by_prio[j] = mask;
}

void decrementer::start()
{
    ThreadConfig c;
    c.m_75 = 0;
    c.entry = (void (*)(void *))&decrementer::expire;
    c.m_40 = 0;
    c.m_48 = 0;
    c.m_52 = 0;
    c.m_56 = 0;
    c.m_64 = 0;
    c.m_72 = 1;
    c.m_16 = 0;
    c.m_73 = 1;
    c.m_74 = 1;
    c.m_32 = (u64)(m_stack + sizeof m_stack - 31) & ~15UL;
    c.m_24 = 0;
    c.arg = this;
    m_thread.configure(&c);
    m_handler.attach(&m_thread);
}

decrementer::decrementer()
    : m_handler(0, 0)
{
    g_decrementer = this;
    m_deadline = -1;
    m_armed = 0x80000000UL;
    park_decrementer();
}
