#include "io_irq.h"
#include "loader_param.h"

typedef unsigned char u8;

u64 g_io_irq_default_config[64] = {
    0x2100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x2100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x2100000E, 0x0, 0x2100000E, 0x2100000E,
    0x2100000E, 0x2100000E, 0x2100000E, 0x0,
    0x2100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x2100000E, 0x2100000E, 0x2100000E, 0x0,
    0x2100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x0, 0x2100000E, 0x2100000E, 0x0,
    0x0, 0x0, 0x2100000E, 0x2100000E,
    0x2100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x1100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x2100000E, 0x2100000E, 0x2000000E, 0x2200000E,
    0x2000000E, 0x2300000E, 0x2300000E, 0x2100000E,
    0x2100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x2100000E, 0x2100000E, 0x2100000E, 0x2100000E,
    0x2100000E, 0x0, 0x0, 0x0,
};
u64 g_io_irq_enabled;

void abend(const char *msg) __attribute__((noreturn));
unsigned int thread_count();
class iic;
iic *cpu_iic(unsigned int cpu);
void iic_set_handler(iic *c, int cls, void (*fn)(void *, void *, io_irq_table *),
                     io_irq_table *arg);

static inline bool chip_type4(u32 id)
{
    return (id >> 24 & 0x3F) == 4;
}

void io_irq_platform_config(io_irq_table *t)
{
    char *ioif1 = (char *)ioif1_address(loader_params()) + 0x80000;
    u64 *cfg = g_io_irq_default_config;
    union {
        u64 word;
        struct {
            u64 : 15;
            u64 source48 : 1;
            u64 : 48;
        } bits;
    } special;
    if (chip_type4(*(volatile u32 *)(ioif1 + 0x7000))) {
        cfg[48] = 0x2300000E;
        special.word = t->m_special;
        special.bits.source48 = 1;
        t->m_special = special.word;
    } else
        special.word = t->m_special;
    t->m_special = special.word | 0x6800000000000UL;
    u32 *config = t->m_config;
    for (u64 off = 0x8200; off != 0x8400; off += 8) {
        u32 v = *cfg++;
        *config++ = v;
        *(volatile u32 *)(t->m_regs + off) = v;
    }
}

void io_irq_init()
{
    if (platform_mode_zero(loader_params()))
        return;
    u64 status = 0;
    g_io_irq_enabled = 1;
    g_io_irq_table = 0;
    u64 regs = ioif1_address(loader_params());
    io_irq_table *t = new (std::nothrow) io_irq_table(&status, (char *)regs);
    if (t == 0 || status != 0)
        abend("EIC driver initialization failed");
    unsigned int n = thread_count();
    for (unsigned int i = 0; i != n; i++)
        iic_set_handler(cpu_iic(i), 11, io_irq_dispatch, t);
    g_io_irq_table = t;
}
