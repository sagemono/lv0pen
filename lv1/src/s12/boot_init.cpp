#define POST_BOOT_INIT
#include "ppe_context.h"
#include "address_space.h"
#include "cellos_std.h"
#include "console.h"
#include "logger.h"

struct boot_init_entry {
    u32 m_empty;
    u32 m_threads;
    void (*m_fn)();
};

extern boot_init_entry s12_init_table[];
extern boot_init_entry s12_init_table_end[];

static inline u32 this_thread()
{
    u32 pir;
    __asm__ volatile("mfspr %0,1023" : "=r"(pir));
    return pir;
}

class boot_init_table {
public:
    ppe_barrier m_barrier;
    boot_init_entry *m_first;
    boot_init_entry *m_last;

    boot_init_table(u32 threads, boot_init_entry *first, boot_init_entry *last)
        __attribute__((used))
    {
        m_barrier.m_state = threads;
        m_barrier.m_count = threads;
        m_first = first;
        m_last = last;
    }

    void begin() __attribute__((used)) { }

    void run() __attribute__((used))
    {
        boot_init_entry *last = m_last;
        for (boot_init_entry *e = m_first; last > e; e++)
            while ((e->m_empty & 1) == 0) {
                m_barrier.wait();
                if (e->m_threads > this_thread())
                    e->m_fn();
                __asm__ volatile("sync" ::: "memory");
                e++;
            }
        m_barrier.wait();
    }
};

__attribute__((used)) static void boot_init_table_end_hook() { }

extern boot_init_table g_boot_init_table;

void boot_init_table_init(u32 threads)
{
    new (&g_boot_init_table) boot_init_table(threads, s12_init_table, s12_init_table_end);
}

void run_boot_init_table()
{
    g_boot_init_table.run();
}

void iic_set_handler(iic *c, u64 source, void (*fn)(), u64 arg)
{
    c->m_handlers[source].arg = arg;
    c->m_handlers[source].fn = *(iic_fn_descriptor *)fn;
}

extern "C" char spurious_interrupt[];

struct cpu_slot {
    char *m_owner;
    u32 pad8;
    u32 m_thread;
};
cpu_slot *get_cpu_slot(u32 cpu);

extern iic *g_iics[2];

struct iic_route;
void iic_route_init(iic_route *r);

iic::iic(cpu_slot *slot)
{
    m_pad0 = (u64)slot;
    m_regs = *(u64 *)(slot->m_owner + 32);
    m_thread = (u64)slot->m_thread * 32;
    memset_stub(m_handlers, 0, sizeof m_handlers);
    *(volatile u64 *)((m_regs + 0x418 + m_thread) | 0x8000000000000000UL) = 248;
    for (int i = 0; i < 19; i++) {
        m_handlers[i].fn = *(iic_fn_descriptor *)spurious_interrupt;
        m_handlers[i].arg = 0;
    }
}

void iic_init()
{
    for (u64 cpu = 0; cpu != 2; cpu++) {
        cpu_slot *slot = get_cpu_slot(cpu);
        iic *c = new (cpu_allocate(sizeof(iic), 0)) iic(slot);
        g_iics[cpu] = c;
        if (__builtin_expect(c == 0, 0))
            abend_memory_shortage();
    }
    iic_route_init((iic_route *)g_iics[0]);
}

ppe_slot::ppe_slot(char *owner)
{
    pad0 = (u64)owner;
    m_next = 0;
    m_space = lv1_address_space();
    m_lpar = 0;
    hv_timers *timers = (hv_timers *)this;
    memset_stub(timers->m_timers, 0, sizeof timers->m_timers);
    m_space->add_ref();
    memset_stub(timers->m_timers, 0, sizeof timers->m_timers);
    timers->m_timers[0].deadline = 0x7FFFFFFFFFFFFFFFUL;
    timers->m_timers[1].deadline = 0x7FFFFFFFFFFFFFFFUL;
    timers->m_timers[2].deadline = 0x7FFFFFFFFFFFFFFFUL;
}

cpu_info::cpu_info(cpu_slot *)
{
    pad0 = 0;
    void *stack = cpu_allocate(interrupt_stack_size(), 16);
    interrupt_stack = (u64)stack;
    u64 left = interrupt_stack_size();
    if (left != 0) {
        u64 *p = (u64 *)stack;
        do {
            *p++ = 0xBABEBABEBABEBABEUL;
            left -= 8;
        } while (left != 0);
    }
    if (interrupt_stack == 0)
        abend_memory_shortage();
}

hv_timer *ppe_slot::add_timer(void (*const &fn)(u64), u64 arg)
{
    spin_lock::lock g((spin_lock *)pad0);
    hv_timers *t = (hv_timers *)this;
    int n = 0;
    if (t->m_timers[0].fn != 0) {
        n = 1;
        if (t->m_timers[1].fn != 0) {
            n = 2;
            if (t->m_timers[2].fn != 0)
                abend_too_many_hdec_handlers();
        }
    }
    hv_timer *h = &t->m_timers[n];
    h->fn = fn;
    h->arg = arg;
    return h;
}
