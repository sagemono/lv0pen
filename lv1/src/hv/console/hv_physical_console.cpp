#define SPIN_LOCK_LATE_LOCK
#include "console.h"
#include "console_devices.h"

struct physical_console_state {
    logical_console *m_console;
    spin_lock m_lock;
    bool m_busy;
};

extern physical_console *g_physical_console_ptr;

physical_console *get_physical_console()
{
    return g_physical_console_ptr;
}

static inline void release_early(spin_lock::lock &g)
{
    spin_lock *l = g.m_lock;
    u32 msr = g.m_msr;
    __asm__ volatile("lwsync" ::: "memory");
    l->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
    g.m_held = false;
}

static inline void acquire_again(spin_lock::lock &g)
{
    g.m_held = true;
    g.acquire_internal();
}

int physical_console::write(const char *buf, u64 len)
{
    physical_console_state *s = (physical_console_state *)this;
    spin_lock::lock g(&s->m_lock);
    u64 done = 0;
    s->m_console->m_out->write(buf, len, &done);
    if (s->m_busy) {
        g.release();
        return 0;
    }
    s->m_busy = true;
    do {
        release_early(g);
        s->m_console->transmit_all();
        acquire_again(g);
    } while (s->m_console->pending() != 0);
    s->m_busy = false;
    g.release();
    return done;
}

void physical_console_construct(physical_console *pc)
{
    physical_console_state *s = (physical_console_state *)pc;
    s->m_busy = false;
    s->m_console = 0;
    s->m_lock.m_word = 0;
    logical_console *c;
    int rc = get_logical_console_table()->construct(1, 2, g_hypervisor_console_request, 0,
                                                    0xFF0, 0xFF0, 0, 0, &c);
    if (rc != 0)
        return;
    logical_console *n = c;
    if (n != 0)
        n->add_ref();
    logical_console *old = s->m_console;
    s->m_console = n;
    if (old != 0)
        old->release();
    spin_lock::late_lock g(&s->m_lock);
    g_physical_console_ptr = pc;
    console_ring *log = (console_ring *)console_log();
    bool no_log = log == 0;
    bool no_log_copy = no_log;
    if (no_log_copy)
        return;
    char ch;
    u64 done = 0;
    while (log->get(&ch) == 0)
        s->m_console->write(1, &ch, &done);
    s->m_console->transmit_all();
}

int physical_console_create()
{
    physical_console *pc = (physical_console *)operator new(16, std::nothrow);
    if (pc == 0)
        return LV1_RESOURCE_SHORTAGE;
    physical_console_construct(pc);
    return 0;
}
