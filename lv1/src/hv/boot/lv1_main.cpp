#define LV1_MAIN_UNIT
#define PPE_CONTEXT_OF_TLS
#define PPE_CONTEXT_TP
#include "ppe_context.h"
#include "console.h"
#include "cellos_std.h"

heap *cpu_heap_entry(long i);
void abend_memory_shortage() __attribute__((noreturn));
void ppe_slot__ctor(void *slot, void *cpu);
void cpu_info__ctor(void *info, void *cpu);
void boot_init_table_init(unsigned int threads);
void heaps_init();
void memory_map_init();
void iic_init();
void init_cpu_release_epochs();
void create_lv1_address_space();

void lv1_idle(u64)
{
}

u64 hv_stack_size()
{
    return 0x2000;
}

u64 interrupt_stack_size()
{
    return 0x2000;
}

ppe_slot *g_lv1_slot;
cpu_info **g_cpu_infos;

u64 lv1_scheduler(unsigned int)
{
    return (u64)g_lv1_slot;
}

cpu_info *get_cpu_info(unsigned int cpu)
{
    return g_cpu_infos[cpu];
}

void create_lv1_ppe()
{
    void *bp = *(void **)sub_2BF304(0);
    ppe_slot *m = (ppe_slot *)cpu_allocate(104, 0);
    if (m == 0) {
        g_lv1_slot = 0;
        goto out_of_memory;
    }
    ppe_slot__ctor(m, bp);
    g_lv1_slot = m;
    g_cpu_infos = (cpu_info **)cpu_allocate(16, 0);
    if (g_cpu_infos == 0)
        abend_memory_shortage();
    for (unsigned int i = 0; i != 2; i++) {
        cpu_info **slot = &g_cpu_infos[i];
        void *c = sub_2BF304(i);
        cpu_info *info = (cpu_info *)cpu_allocate(32, 0);
        if (info != 0)
            cpu_info__ctor(info, c);
        *slot = info;
        if (g_cpu_infos[i] == 0)
            abend_memory_shortage();
    }
    heap *heaps[2];
    stockpile *pools[2];
    auto_release_object **releases[2];
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i != n; i++) {
        heaps[i] = cpu_heap_entry(i);
        pools[i] = cpu_page_pool(i);
        releases[i] = cpu_release_pool(i);
    }
    u64 hrmor;
    partition_ppe *part = *(partition_ppe **)sub_2BF304(0);
    __asm__ volatile("mfspr %0,313" : "=r"(hrmor));
    lpar_ppe *p = create_lpar_ppe(part, hrmor, 0x4000000000UL, (u64)lv1_idle, 0, heaps, pools, releases);
    if (__builtin_expect(p == 0, 0))
out_of_memory:
        abend_memory_shortage();
    ppe_slot_set(g_lv1_slot, p);
}

extern char g_bss_start[], g_bss_end[];
extern char g_sbss_start[], g_sbss_end[];

u64 lv1_start(u64 info)
{
    __asm__ volatile("mtspr 318,%0" : : "r"(6UL));
    __asm__ volatile("mtspr 1009,%0" : : "r"(0x9C30104000000000UL));
    __asm__ volatile("mtspr 1009,%0" : : "r"(0x9E30104000000000UL));
    __asm__ volatile("mtspr 1009,%0" : : "r"(0x9C30104000000000UL));
    __asm__ volatile("mtspr 1012,%0" : : "r"(0x3F0000000000UL));
    __asm__ volatile("mtspr 1012,%0" : : "r"(0x803F0000000000UL));
    __asm__ volatile("mtspr 1012,%0" : : "r"(0x3F0000000000UL));
    __asm__ volatile("mtspr 1008,%0" : : "r"(0x2CE00000000UL));
    __asm__ volatile("mtspr 1014,%0" : : "r"(0UL));
    __asm__ volatile("mtspr 1017,%0" : : "r"(0x1001400000000UL));
    __asm__ volatile("mtspr 921,%0" : : "r"(0x207D0000UL));
    __asm__ volatile("mtspr 922,%0" : : "r"(0x4000UL));
    __asm__ volatile("isync");
    __asm__ volatile("mtspr 152,%0" : : "r"(0xC00000UL));
    if (info != 0) {
        u64 pvr;
        __asm__ volatile("mfpvr %0" : "=r"(pvr));
        u64 v = (u32)pvr;
        if (__builtin_expect((v & 0xFFFF0000) == 0x700000, 1) && __builtin_expect((v & 0xFFFF) == 0, 0)) {
            register u64 r3 __asm__("r3") = 86;
            register const char *r4 __asm__("r4") = "source lv1_runtime.tcl";
            register u64 r5 __asm__("r5") = 22;
            __asm__ volatile(".long 0xeaeb0" : : "r"(r3), "r"(r4), "r"(r5));
        }
        memset_stub(g_bss_start, 0, g_bss_end - g_bss_start);
        memset_stub(g_sbss_start, 0, g_sbss_end - g_sbss_start);
        loader_params_init((loader_info *)info);
        console_log_init(0, 0);
        *(volatile u64 *)0x20000500948UL = 0x900000000000000UL;
        boot_init_table_init(2);
        heaps_init();
        init_cpu_release_epochs();
        create_lv1_address_space();
        memory_map_init();
        iic_init();
        create_lv1_ppe();
    }
    unsigned int cpu = cpu_id();
    (void)cpu;
    u64 ctrl;
    __asm__ volatile("mfspr %0,136" : "=r"(ctrl));
    unsigned int thread;
    __asm__("cntlzw %0,%1" : "=r"(thread) : "r"(ctrl));
    ppe_context *ctx = g_lv1_slot->m_next->context(thread);
    return ctx->tp();
}
