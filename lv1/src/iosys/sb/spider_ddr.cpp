#include "loader_param.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_static.h"

typedef unsigned int u32;

struct spider_ddr_timing {
    u32 v[17];
};
extern const spider_ddr_timing g_spider_ddr_timing_a;
extern const spider_ddr_timing g_spider_ddr_timing_b;

static inline u64 time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}

class spider_ddr {
public:
    char *m_regs;
    u64 m_ticks_per_usec;
    u64 m_size;
    u32 : 2;
    u32 m_kind : 6;
    u32 : 8;
    u32 m_module : 8;
    u32 : 8;
    int m_mode;
    u32 m_mr;
    u32 m_emr;
    bool m_ok;

    spider_ddr(char *regs, bool ok);
    volatile u32 &reg(u64 off) { return *(volatile u32 *)(m_regs + off); }
    void delay(u64 usec)
    {
        long end = time_base() + (usec / m_ticks_per_usec + (usec % m_ticks_per_usec != 0));
        while (end > (long)time_base())
            ;
    }

    char *base();
    u32 update_600(u32 v, u32 mask);
    u32 update_650(u32 v, u32 mask);
    void set_640(u32 v);
    u32 get_640();
    u32 get_630();
    void set_620(u32 n);
    int set_window(u64 start, u64 size, int keep);
    void init(int mode);
};

spider_ddr *g_spider_ddr;

char *spider_ddr::base()
{
    return m_regs + 0x20000000;
}

u32 spider_ddr::update_600(u32 v, u32 mask)
{
    u32 old = reg(0x600);
    reg(0x600) = (old & ~mask) | (v & mask);
    return old;
}

u32 spider_ddr::update_650(u32 v, u32 mask)
{
    u32 old = reg(0x650);
    reg(0x650) = (old & ~mask) | (v & mask);
    return old;
}

void spider_ddr::set_640(u32 v)
{
    reg(0x640) = v;
}

u32 spider_ddr::get_640()
{
    return reg(0x640);
}

u32 spider_ddr::get_630()
{
    return reg(0x630);
}

void spider_ddr::set_620(u32 n)
{
    reg(0x620) = ((n - 1) & 0x80000000) + 0x80000000;
}

int spider_ddr::set_window(u64 start, u64 size, int keep)
{
    int ok = 1;
    u64 s = (u32)(start + 15) & ~15u;
    u64 limit = *(u32 *)((char *)this + 20);
    if (__builtin_expect(limit <= s, 0))
        return 0;
    u64 n = (u32)(size + 31) & ~31u;
    reg(0x610) = s;
    if (keep == 0) {
        if (n <= 31)
            return 0;
        reg(0x620) = n - 16;
    }
    return ok;
}

void spider_ddr::init(int mode)
{
    if (m_kind != 1)
        return;
    m_mode = mode;
    u64 large = 0;
    if (loader_param_get(loader_params(), "sys.lv1.large_pciex", &large) && large == 1)
        m_size = 0x10000000;
    else
        m_size = 0x20000000;

    *(volatile u32 *)(m_regs + 0x87020) |= 2;
    *(volatile u32 *)(m_regs + 0x87030) |= 2;
    u32 rows;
    if (m_size == 0x10000000)
        rows = 0x200004DA;
    else if (m_size == 0x20000000)
        rows = 0x200004E2;
    else
        abend("spider_ddr: module size is not supported.\n");
    reg(0x3560) = rows;
    reg(0x770) = rows;

    if (m_mode == 2) {
        m_mr |= 0x232;
        m_emr |= 0x4020;
    } else {
        m_mr |= 0x232;
        m_emr |= 0x4010;
    }
    reg(0x500) = 2;
    u32 t0 = 0x0C02020C, t1 = 0x00040402, t2 = 0x02010604, t3 = 0x9C040302, t4 = 0x200607A6;
    if (m_mode != 2) {
        t0 = 0x07010209;
        t1 = 0x0A030302;
        t2 = 0x01010603;
        t3 = 0x88830004;
        t4 = 0x20040584;
    }
    reg(0x400) = t0;
    reg(0x410) = t1;
    reg(0x420) = t2;
    reg(0x430) = t3;
    reg(0x440) = t4;

    spider_ddr_timing t = m_module == 1 ? g_spider_ddr_timing_a : g_spider_ddr_timing_b;
    for (u32 i = 0; i < 17; i++)
        reg(0x510) = ((i << 16) & 0x1F0000) | (t.v[i] & 0x1FF);
    reg(0x520) = 0;
    reg(0x530) = 0x7FFFFFF;
    reg(0x540) = 0xFFF;
    reg(0x4C0) = 88 - (m_mode != 1);
    reg(0x450) = m_module == 1 ? 0xF91C : 0xF93C;
    delay(400);
    reg(0x450) |= 1;
    delay(2);

    reg(0x460) = 4;
    reg(0x470) = m_emr;
    reg(0x460) = 1;
    m_mr |= 0x100;
    reg(0x470) = m_mr;
    reg(0x460) = 1;
    reg(0x460) = 4;
    reg(0x460) = 2;
    reg(0x460) = 2;
    m_mr &= ~0x100;
    reg(0x470) = m_mr;
    reg(0x460) = 1;
    reg(0x470) = m_emr;
    reg(0x460) = 1;
    delay(1000);

    reg(0x480) = 0x01000514;
    reg(0x500) = 3;
    reg(0x450) |= 2;
    while (__builtin_expect((reg(0x450) & 2) == 0, 1))
        ;

    volatile u32 *p = (volatile u32 *)(m_regs + 0x20000000);
    *p = 0xCAFEBABE;
    m_ok = *p == 0xCAFEBABE;
    if (m_size == 0x20000000) {
        p = (volatile u32 *)(m_regs + 0x30000000);
        *p = 0xCAFEBABE;
        m_ok = *p == 0xCAFEBABE;
    }
}

inline spider_ddr::spider_ddr(char *regs, bool ok)
{
    *(u32 *)((char *)this + 24) = 0;
    m_mode = 0;
    m_mr = 0;
    m_emr = 0;
    m_ok = ok;
    *(u32 *)((char *)this + 24) = *(volatile u32 *)(regs + 0x87000);
    m_regs = regs;
    m_ticks_per_usec = 80;
    m_size = 0;
    u64 clk = 0;
    loader_param_get(loader_params(), "be.0.tb_clk", &clk);
    if (clk != 0)
        m_ticks_per_usec = clk / 1000000;
    if (__builtin_expect(m_ticks_per_usec == 0, 0))
        m_ticks_per_usec = 80;
}

void spider_ddr_init()
{
    loader_param_table *t = loader_params();
    bool zero = platform_mode_zero(t);
    if (__builtin_expect(zero, 0))
        return;
    char *regs = (char *)ioif1_address(t);
    g_spider_ddr = new (std::nothrow) spider_ddr(regs, zero);
    g_spider_ddr->init(0);
}
