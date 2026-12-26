#include "spu_manager.h"
#include "ux_runtime.h"
#include "isolated_spe.h"
#include "irq_mask.h"
#include "loader_param.h"

u64 g_timebase_freq;
extern int g_debug_interface;

typedef void (*core_hook)(int c);
core_hook set_idle_hook(core_hook h);
void ux_abort() __attribute__((noreturn));
void set_thread_mode_kernel(u64 mode);

typedef void (*log_handler)(void);
void log_set_handler(int which, log_handler h);
void log_set_threshold(unsigned int level);
struct component_info {
    int id;
    int value;
};
class component_info_table {
public:
    int get(int id, component_info **out, int flags);
};
component_info_table *get_component_info_table();
void lv1_log_handler();

u64 ps_to_ticks(u64 ps)
{
    return ps / (1000000000000UL / g_timebase_freq);
}

u64 ticks_to_ps(u64 ticks)
{
    return (1000000000000UL / g_timebase_freq) * ticks;
}

void lv1_panic(const char *msg)
{
    core_hook hook = set_idle_hook(0);
    if (hook != 0) {
        set_idle_hook(hook);
        ux_printf("%s\n", msg);
    }
    ux_abort();
}

void apply_debug_interface()
{
    set_thread_mode_kernel((u32)g_debug_interface);
}

int irq_group_of(unsigned int irq)
{
    return g_irq_mask->group_of(irq);
}

unsigned int irq_take_pending()
{
    irq_mask *m = g_irq_mask;
    int irq = m->pending();
    if (irq >= 0)
        m->raise(irq);
    return irq;
}

void irq_disable_and_end(int irq)
{
    irq_mask *m = g_irq_mask;
    m->set_enabled(1UL << irq, 0);
    m->lower(irq);
}

void irq_end(unsigned int irq)
{
    g_irq_mask->lower(irq);
}

int irq_set_level(unsigned int level)
{
    return g_irq_mask->set_level(level);
}

u64 irq_disable(int irq)
{
    return g_irq_mask->set_enabled(1UL << irq, 0);
}

u64 irq_enable(int irq)
{
    return g_irq_mask->set_enabled(1UL << irq, -1);
}

u64 timer_read_tb()
{
    return g_decrementer->read_tb();
}

void timer_disarm()
{
    g_decrementer->disarm();
}

void timer_arm(u64 deadline)
{
    g_decrementer->arm(deadline);
}

int spu_is_running(unsigned long spu_id, bool *running)
{
    return g_spu_manager->is_running(spu_id, running);
}

int spu_run(unsigned long spu_id)
{
    return g_spu_manager->run(spu_id);
}

int spu_is_stopped(unsigned long spu_id, bool *stopped)
{
    return g_spu_manager->is_stopped(spu_id, stopped);
}

int spu_handle_class2_interrupt(unsigned long spu_id, u64 status, u64 *clear,
                                u64 *a, u64 *b)
{
    return g_spu_manager->handle_class2_interrupt(spu_id, status, clear, a, b);
}

int spu_handle_class0_interrupt(unsigned long spu_id, u64 status, u64 *clear,
                                u64 *a, u64 *b)
{
    return g_spu_manager->handle_class0_interrupt(spu_id, status, clear, a, b);
}

int spu_exit_isolation(unsigned long spu_id)
{
    return g_spu_manager->exit_isolation(spu_id);
}

int spu_load_lv1ldr(unsigned long spu_id, const void *params)
{
    return g_spu_manager->load_lv2ldr_mode4(spu_id, (long)params);
}

int spu_load_isoldr(unsigned long spu_id, long a0, long a1, long a2, long a3, long a4,
                    long a5, long a6)
{
    return g_spu_manager->load_isoldr(spu_id, a0, a1, a2, a3, a4, a5, a6);
}

int spu_load_lv2ldr(unsigned long spu_id, long a0, long a1, long a2)
{
    return g_spu_manager->load_lv2ldr(spu_id, a0, a1, a2);
}

int spu_load_appldr(unsigned long spu_id, long a0, long a1)
{
    return g_spu_manager->load_appldr(spu_id, a0, a1);
}

void lv1_log_init()
{
    log_set_handler(0, lv1_log_handler);
    component_info *info;
    get_component_info_table()->get(17, &info, 0);
    log_set_threshold(info->value);
}

void nucleus_enable();
class MMU {
public:
    static void initialize();
};

extern const int g_irq_levels[64];

extern u64 g_lv0_interrupts[];

extern char g_s10_end[];
u64 g_core_memory;
u32 g_core_memory_size;

void decrementer_start()
{
    g_decrementer->start();
}

void nucleus_start()
{
    nucleus_enable();
}

inline lv0_interrupts::lv0_interrupts()
{
    m_mask.set_levels(g_irq_levels);
}

void platform_configure(CoreConfig *cfg)
{
    new (g_lv0_interrupts) lv0_interrupts;
    u64 tb = 0;
    loader_param_get(loader_params(), "be.0.tb_clk", &tb);
    g_timebase_freq = tb;
    if (platform_mode_zero(loader_params()))
        g_timebase_freq = 2700000;
    g_core_memory = (u64)g_s10_end;
    g_core_memory_size = 1;
    cfg->m_0 = 64;
    cfg->m_stack_size = 4096;
    cfg->m_4 = 32;
    cfg->m_28 = 4096;
    cfg->m_32 = 0x8000;
}

void mmu_start()
{
    MMU::initialize();
}
