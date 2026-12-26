#define LPM_SIGNAL_DETACH_ATTR __attribute__((used))
#define SPIN_LOCK_PLAIN_DTOR
#include "lpm_signal.h"
#include "cpu.h"
#include "ppe_context.h"
#include "lpm.h"
#include "loader_param.h"

extern "C" void *memset(void *, int, unsigned long) __asm__("_Z11memset_stubPvim");

extern const u64 lpm_group30_select[20];
extern const u64 lpm_group6_hid1_mask[4];
extern const u64 lpm_group6_trigger_mask[4];
extern const u64 lpm_group6_hid1_value[2][4];
extern const u64 lpm_group7_hid1_mask[4];
extern const u64 lpm_group7_trigger_mask[4];
extern const u64 lpm_group7_trigger_value[3][4];

static inline u64 lpm_signal_mfspr_trigger()
{
    u64 v;
    __asm__ volatile("mfspr %0,1014" : "=r"(v));
    return v;
}

static inline void lpm_signal_mtspr_trigger(u64 v)
{
    __asm__ volatile("mtspr 1014,%0" : : "r"(v));
}

static inline void lpm_put(u64 *field, u64 value)
{
    *field = value;
}

u64 lpm_signal_group::set(const lpm_signal_setting *s)
{
    m_setting = *s;
    return 0;
}

void lpm_signal_group::enable()
{
}

void lpm_signal_group::disable()
{
}

void lpm_signal_group::attach()
{
    if (__builtin_expect(m_attached == 0, 1)
        && __builtin_expect(m_setting.m_signal != 0, 1)) {
        spin_lock::lock g(&m_lock);
        enable();
        m_attached = 1;
    }
}

u64 lpm_signal_group::try_set(const lpm_signal_setting *s)
{
    if (__builtin_expect(m_attached != 0, 0))
        return -11;
    spin_lock::lock g(&m_lock);
    return set(s);
}

extern u64 lpm_reg_offset[18];
extern u64 lpm_reg64_offset[4];

void lpm_regs::detach(spin_lock::lock *g)
{
}

u32 lpm_regs::read(spin_lock::lock *g, int reg)
{
    u32 v = *(volatile u32 *)(m_mmio + lpm_reg_offset[reg]);
    m_shadow[reg] = v;
    return v;
}

u64 lpm_regs::write64(spin_lock::lock *g, int reg, u64 value)
{
    u64 old = m_shadow64[reg];
    m_shadow64[reg] = value;
    *(volatile u64 *)(m_mmio + lpm_reg64_offset[reg]) = value;
    return old;
}

bool lpm_platform_allows()
{
    u64 zero = platform_mode_zero(loader_params());
    bool no = zero != 0;
    return !no;
}

lpm_regs::lpm_regs(u64 mmio)
    : m_mmio(mmio), m_shadow64(), m_shadow()
{
}

lpm_regs::~lpm_regs()
{
}

u32 lpm_regs::modify(spin_lock::lock *g, int reg, u32 value, u32 mask)
{
    u32 old = m_shadow[reg];
    if (mask != 0) {
        u32 v = (old & ~mask) | (value & mask);
        m_shadow[reg] = v;
        *(volatile u32 *)(m_mmio + lpm_reg_offset[reg]) = v;
    }
    return old;
}

u64 lpm_regs::read64(spin_lock::lock *g, int reg)
{
    u64 v = *(volatile u64 *)(m_mmio + lpm_reg64_offset[reg]);
    m_shadow64[reg] = v;
    return v;
}

void lpm_regs::reset()
{
    spin_lock::lock g(&m_lock);
    for (int i = 0; i < 18; i++) {
        m_shadow[i] = 0;
        *(volatile u32 *)(m_mmio + lpm_reg_offset[i]) = 0;
    }
    m_shadow64[2] = 0;
    *(volatile u64 *)(m_mmio + lpm_reg64_offset[2]) = 0;
    m_shadow64[3] = 0;
    *(volatile u64 *)(m_mmio + lpm_reg64_offset[3]) = 0;
    m_shadow[LPM_REG_PM_STATUS] = *(volatile u32 *)(m_mmio + lpm_reg_offset[LPM_REG_PM_STATUS]);
    __asm__("" : "+m"(g));
}

int sub_2BF2EC();
u32 get_max_spu_count();
void spe_hang_init(unsigned int node);

void lpm_debug_bus_init()
{
    if (__builtin_expect(platform_mode_zero(loader_params()), 0))
        return;
    int flags = *(int *)(ioif1_address(loader_params()) + 0x8010C);
    int nodes = sub_2BF2EC();
    if (nodes == 0)
        return;
    for (u32 node = 0; (int)node != nodes; node++) {
        char *base = (char *)lpm_node_info_of(node)->m_base;
        *(volatile u64 *)(base + 0x500858) |= 4;
        *(volatile u64 *)(base + 0x500958) |= 0x0400000000000000UL;
        *(volatile u64 *)(base + 0x509C98) |= 0x1000000;
        *(volatile u64 *)(base + 0x50A010) |= 0x0000080000000000UL;
        u32 spes = *(volatile u32 *)((u64)base | 0x8000000000509C38UL);
        u32 count = get_max_spu_count();
        volatile u64 *spe = (volatile u64 *)(base + 0x4003C8);
        u32 bit = 128;
        for (u32 i = 0; i < count; i++) {
            if (spes & bit)
                spe[(u64)i << 10] |= 0x2000000;
            bit >>= 1;
        }
        if (flags < 0)
            *(volatile u64 *)(base + 0x511448) |= 0x0000400000000000UL;
        spe_hang_init(0);
    }
}

class lpm_signal_group_60 : public lpm_signal_group {
public:
    lpm_signal_group_60(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_60();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_60::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_60::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r508600 = reg(0x508600);
    u64 r511400 = reg(0x511400);
    u64 r511000 = reg(0x511000);
    u64 keep2, set2;
    switch (code) {
    case 3:
        keep2 = ~0x807e000000000000ULL;
        lpm_put(&set2, ((u64)v << 49) | 0x8000000000000000ULL);
        break;
    case 1:
        keep2 = ~0xf860000000000000ULL;
        lpm_put(&set2, (((u64)v & 0x1fULL) << 59) | 0x8060000000000000ULL);
        break;
    default:
        keep2 = ~0ULL;
        lpm_put(&set2, 0);
    }
    reg(0x508600) = (r508600 & ~0x800000000000f000ULL) | 0x800000000000f000ULL;
    reg(0x511400) = (r511400 & ~0x8060000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511000) = (r511000 & keep2) | set2;
}

void lpm_signal_group_60::disable()
{
    u64 r508600 = reg(0x508600);
    reg(0x508600) = r508600 & ~0xf0f00000ULL;
}

lpm_signal_group_60::~lpm_signal_group_60()
{
    detach();
}

class lpm_signal_group_59 : public lpm_signal_group {
public:
    lpm_signal_group_59(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_59();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_59::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_59::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r508600 = reg(0x508600);
    u64 r508618 = reg(0x508618);
    u64 r511c00 = reg(0x511c00);
    u64 r511400 = reg(0x511400);
    u64 r511000 = reg(0x511000);
    u64 keep0, set0;
    switch (code) {
    case 3:
        keep0 = ~0x8000000000f00000ULL;
        lpm_put(&set0, (((u64)v & 0x1fULL) << 59) | 0x8000000000000000ULL);
        break;
    case 1:
        keep0 = ~0x80000000f0000000ULL;
        lpm_put(&set0, ((u64)v << 49) | 0x8000000000000000ULL);
        break;
    default:
        keep0 = ~0ULL;
        lpm_put(&set0, 0x8000000000000000ULL);
    }
    reg(0x508600) = (r508600 & keep0) | set0;
    reg(0x508618) = (r508618 & ~0x10000ULL) | 0x10000ULL;
    reg(0x511c00) = (r511c00 & ~0x400000000000ULL) | 0x400000000000ULL;
    reg(0x511400) = (r511400 & ~0x8060000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511000) = (r511000 & ~0x8060000000000000ULL) | 0x8000000000000000ULL;
}

void lpm_signal_group_59::disable()
{
    u64 r508600 = reg(0x508600);
    u64 r508618 = reg(0x508618);
    reg(0x508600) = r508600 & ~0xf0f00000ULL;
    reg(0x508618) = r508618 & ~0x10000ULL;
}

lpm_signal_group_59::~lpm_signal_group_59()
{
    detach();
}

class lpm_signal_group_58 : public lpm_signal_group {
public:
    lpm_signal_group_58(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_58();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_58::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_58::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r508600 = reg(0x508600);
    u64 r511c70 = reg(0x511c70);
    u64 r511000 = reg(0x511000);
    u64 r511400 = reg(0x511400);
    u64 keep2, set2;
    switch (code) {
    case 3:
        lpm_put(&keep2, ~0xf860000000000000ULL);
        lpm_put(&set2, (((u64)v & 0x1fULL) << 59) | 0x8060000000000000ULL);
        break;
    case 1:
        lpm_put(&keep2, ~0x807e000000000000ULL);
        lpm_put(&set2, ((u64)v << 49) | 0x8000000000000000ULL);
        break;
    default:
        lpm_put(&keep2, ~0ULL);
        lpm_put(&set2, 0);
    }
    reg(0x508600) = (r508600 & ~0x800000f000000000ULL) | 0x800000f000000000ULL;
    reg(0x511c70) = r511c70 & ~0x70000000ULL;
    reg(0x511400) = (r511400 & keep2) | set2;
    reg(0x511000) = (r511000 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
}

void lpm_signal_group_58::disable()
{
    u64 r508600 = reg(0x508600);
    reg(0x508600) = r508600 & ~0xf000000000ULL;
}

lpm_signal_group_58::~lpm_signal_group_58()
{
    detach();
}

class lpm_signal_group_57 : public lpm_signal_group {
public:
    lpm_signal_group_57(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_57();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_57::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_57::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r508600 = reg(0x508600);
    u64 r511c70 = reg(0x511c70);
    u64 r511000 = reg(0x511000);
    u64 r511400 = reg(0x511400);
    u64 keep2, set2;
    switch (code) {
    case 3:
        keep2 = ~0xf860000000000000ULL;
        lpm_put(&set2, (((u64)v & 0x1fULL) << 59) | 0x8000000000000000ULL);
        break;
    case 1:
        keep2 = ~0x807e000000000000ULL;
        lpm_put(&set2, ((u64)v << 49) | 0x8060000000000000ULL);
        break;
    default:
        keep2 = ~0ULL;
        lpm_put(&set2, 0);
    }
    reg(0x508600) = (r508600 & ~0x8000f00000000000ULL) | 0x8000f00000000000ULL;
    reg(0x511c70) = (r511c70 & ~0xe000000387ULL) | 0x8000000000ULL;
    reg(0x511400) = (r511400 & keep2) | set2;
    reg(0x511000) = (r511000 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
}

void lpm_signal_group_57::disable()
{
    u64 r508600 = reg(0x508600);
    u64 r511c70 = reg(0x511c70);
    reg(0x508600) = r508600 & ~0xf00000000000ULL;
    reg(0x511c70) = r511c70 & ~0xe000000000ULL;
}

lpm_signal_group_57::~lpm_signal_group_57()
{
    detach();
}

class lpm_signal_group_56 : public lpm_signal_group {
public:
    lpm_signal_group_56(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_56();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_56::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_56::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r513000 = reg(0x513000);
    u64 r511440 = reg(0x511440);
    u64 r508600 = reg(0x508600);
    u64 r511000 = reg(0x511000);
    u64 r511400 = reg(0x511400);
    u64 keep4, set4;
    switch (code) {
    case 3:
        keep4 = ~0xf8600000001c0000ULL;
        lpm_put(&set4, (((u64)v & 0x1fULL) << 59) | 0x8060000000080000ULL);
        break;
    case 1:
        keep4 = ~0x807e0000001c0000ULL;
        lpm_put(&set4, ((u64)v << 49) | 0x8000000000080000ULL);
        break;
    default:
        keep4 = ~0ULL;
        lpm_put(&set4, 0);
    }
    reg(0x513000) = (r513000 & ~0x80000000f8000000ULL) | 0x8000000040000000ULL;
    reg(0x511440) = (r511440 & ~0x8000787010000000ULL) | 0x8000202010000000ULL;
    reg(0x508600) = (r508600 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511000) = (r511000 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511400) = (r511400 & keep4) | set4;
}

void lpm_signal_group_56::disable()
{
    u64 a = reg(0x513000);
    u64 b = reg(0x511440);
    u64 c = reg(0x511440);
    reg(0x513000) = (a & ~0xf8000000ULL) | 0x80000000ULL;
    reg(0x511440) = (b & ~0x787010000000ULL) | 0x404000000000ULL;
    reg(0x511400) = (c & ~0x1c0000ULL) | 0x100000ULL;
}

lpm_signal_group_56::~lpm_signal_group_56()
{
    detach();
}

class lpm_signal_group_55 : public lpm_signal_group {
public:
    lpm_signal_group_55(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_55();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_55::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_55::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r512000 = reg(0x512000);
    u64 r511040 = reg(0x511040);
    u64 r508600 = reg(0x508600);
    u64 r511400 = reg(0x511400);
    u64 r511000 = reg(0x511000);
    u64 keep4, set4;
    switch (code) {
    case 3:
        lpm_put(&keep4, ~0x807e0000001c0000ULL);
        lpm_put(&set4, ((u64)v << 49) | 0x8060000000080000ULL);
        break;
    case 1:
        lpm_put(&keep4, ~0xf8600000001c0000ULL);
        lpm_put(&set4, (((u64)v & 0x1fULL) << 59) | 0x8000000000080000ULL);
        break;
    default:
        lpm_put(&keep4, ~0ULL);
        lpm_put(&set4, 0);
    }
    reg(0x512000) = (r512000 & ~0x80000000f8000000ULL) | 0x8000000040000000ULL;
    reg(0x511040) = (r511040 & ~0x8000787010000000ULL) | 0x8000202010000000ULL;
    reg(0x508600) = (r508600 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511400) = (r511400 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511000) = (r511000 & keep4) | set4;
}

void lpm_signal_group_55::disable()
{
    u64 a = reg(0x512000);
    u64 b = reg(0x511040);
    u64 c = reg(0x511040);
    reg(0x512000) = (a & ~0xf8000000ULL) | 0x80000000ULL;
    reg(0x511040) = (b & ~0x787010000000ULL) | 0x404000000000ULL;
    reg(0x511000) = (c & ~0x1c0000ULL) | 0x100000ULL;
}

lpm_signal_group_55::~lpm_signal_group_55()
{
    detach();
}

class lpm_signal_group_54 : public lpm_signal_group {
public:
    lpm_signal_group_54(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_54();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_54::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_54::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r513000 = reg(0x513000);
    u64 r511440 = reg(0x511440);
    u64 r508600 = reg(0x508600);
    u64 r511000 = reg(0x511000);
    u64 r511400 = reg(0x511400);
    u64 keep4, set4;
    switch (code) {
    case 3:
        lpm_put(&keep4, ~0x81e0000000000000ULL);
        lpm_put(&set4, ((u64)v << 53) | 0x8000000000000000ULL);
        break;
    case 1:
        lpm_put(&keep4, ~0x807e000000000000ULL);
        lpm_put(&set4, ((u64)v << 49) | 0x8060000000000000ULL);
        break;
    default:
        lpm_put(&keep4, ~0ULL);
        lpm_put(&set4, 0);
    }
    reg(0x513000) = (r513000 & ~0x800000f800000000ULL) | 0x8000004000000000ULL;
    reg(0x511440) = (r511440 & ~0x8f00000010000000ULL) | 0x8400000010000000ULL;
    reg(0x508600) = (r508600 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511000) = (r511000 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511400) = (r511400 & keep4) | set4;
}

void lpm_signal_group_54::disable()
{
    u64 r513000 = reg(0x513000);
    u64 r511440 = reg(0x511440);
    reg(0x513000) = (r513000 & ~0xf800000000ULL) | 0x8000000000ULL;
    reg(0x511440) = (r511440 & ~0xf00000010000000ULL) | 0x800000000000000ULL;
}

lpm_signal_group_54::~lpm_signal_group_54()
{
    detach();
}

class lpm_signal_group_53 : public lpm_signal_group {
public:
    lpm_signal_group_53(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_53();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_53::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_53::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    u64 r512000 = reg(0x512000);
    u64 r511040 = reg(0x511040);
    u64 r508600 = reg(0x508600);
    u64 r511400 = reg(0x511400);
    u64 r511000 = reg(0x511000);
    u64 keep4, set4;
    switch (code) {
    case 3:
        lpm_put(&keep4, ~0x807e000000000000ULL);
        lpm_put(&set4, ((u64)v << 49) | 0x8000000000000000ULL);
        break;
    case 1:
        lpm_put(&keep4, ~0xf860000000000000ULL);
        lpm_put(&set4, (((u64)v & 0x1fULL) << 59) | 0x8060000000000000ULL);
        break;
    default:
        lpm_put(&keep4, ~0ULL);
        lpm_put(&set4, 0);
    }
    reg(0x512000) = (r512000 & ~0x800000f800000000ULL) | 0x8000004000000000ULL;
    reg(0x511040) = (r511040 & ~0x8f00000010000000ULL) | 0x8400000010000000ULL;
    reg(0x508600) = (r508600 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511400) = (r511400 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    reg(0x511000) = (r511000 & keep4) | set4;
}

void lpm_signal_group_53::disable()
{
    u64 r512000 = reg(0x512000);
    u64 r511040 = reg(0x511040);
    reg(0x512000) = (r512000 & ~0xf800000000ULL) | 0x8000000000ULL;
    reg(0x511040) = (r511040 & ~0xf00000010000000ULL) | 0x800000000000000ULL;
}

lpm_signal_group_53::~lpm_signal_group_53()
{
    detach();
}

class lpm_signal_group_24 : public lpm_signal_group {
public:
    lpm_signal_group_24(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_24();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_24::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_24::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    unsigned char value = m_setting.m_value;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 off = (bit << 13) + 0x400580;
    u64 v = value;
    u64 dead = reg(off);
    volatile u64 &control = reg(0x4003c8 + (bit << 13));
    u64 r4003c8 = control;
    (void)dead;
    u64 set, trace, keep;
    switch ((unsigned int)code) {
    case 3:
        if ((bit & 1) == 0) {
            keep = ~0xf0e000000ULL;
            lpm_put(&set, (v << 32) | 0x6000000ULL);
            trace = 0x8018000000000ULL;
        } else {
            keep = ~0xf000e000000ULL;
            lpm_put(&set, (v << 40) | 0xa000000ULL);
            trace = 0x8018000000000ULL;
        }
        break;
    case 1:
        if ((bit & 1) == 0) {
            keep = ~0xf000e000000ULL;
            lpm_put(&set, (v << 40) | 0x6000000ULL);
            trace = 0x2018000000000ULL;
        } else {
            keep = ~0xf0e000000ULL;
            lpm_put(&set, (v << 32) | 0xa000000ULL);
            trace = 0x2018000000000ULL;
        }
        break;
    default:
        keep = ~0ULL;
        lpm_put(&set, 0x2000000ULL);
        trace = 0;
    }
    control = (r4003c8 & keep) | set;
    reg(off) = trace;
}

void lpm_signal_group_24::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    spe_reg(bit, 0x400580) = spe_reg(bit, 0x400580) & ~0xa018000000000ULL;
    spe_reg(bit, 0x4003c8) = spe_reg(bit, 0x4003c8) & ~0xf0f0c000000ULL;
}

lpm_signal_group_24::~lpm_signal_group_24()
{
    detach();
}

class lpm_signal_group_23 : public lpm_signal_group {
public:
    lpm_signal_group_23(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_23();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_23::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_23::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    unsigned char value = m_setting.m_value;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 v = value;
    volatile u64 &control = reg(0x4003c8 + (bit << 13));
    u64 r4003c8 = control;
    u64 keep, set;
    switch ((unsigned int)code) {
    case 3:
        if ((bit & 1) == 0) {
            keep = ~0xf0e018080ULL;
            set = (v << 32) | 0x6010000ULL | 0x80ULL;
        } else {
            keep = ~0xf000e018080ULL;
            set = (v << 40) | 0xa010000ULL | 0x80ULL;
        }
        break;
    case 1:
        if ((bit & 1) == 0) {
            keep = ~0xf000e018080ULL;
            set = (v << 40) | 0x6010000ULL | 0x8000ULL;
        } else {
            keep = ~0xf0e018080ULL;
            set = (v << 32) | 0xa010000ULL | 0x8000ULL;
        }
        break;
    default:
        keep = ~0ULL;
        set = 0x2000000ULL;
    }
    control = set | (r4003c8 & keep);
}

void lpm_signal_group_23::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 r4003c8 = spe_reg(bit, 0x4003c8);
    spe_reg(bit, 0x4003c8) = r4003c8 & ~0xf0f0c018080ULL;
}

lpm_signal_group_23::~lpm_signal_group_23()
{
    detach();
}

class lpm_signal_group_22 : public lpm_signal_group {
public:
    lpm_signal_group_22(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_22();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_22::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_22::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    unsigned char value = m_setting.m_value;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 v = value;
    volatile u64 &control = reg(0x4003c8 + (bit << 13));
    u64 r4003c8 = control;
    u64 keep, set;
    switch ((unsigned int)code) {
    case 3:
        if ((bit & 1) == 0) {
            keep = ~0xf0e018080ULL;
            set = (v << 32) | 0x6000000ULL | 0x80ULL;
        } else {
            keep = ~0xf000e018080ULL;
            set = (v << 40) | 0xa000000ULL | 0x80ULL;
        }
        break;
    case 1:
        if ((bit & 1) == 0) {
            keep = ~0xf000e018080ULL;
            set = (v << 40) | 0x6000000ULL | 0x8000ULL;
        } else {
            keep = ~0xf0e018080ULL;
            set = (v << 32) | 0xa000000ULL | 0x8000ULL;
        }
        break;
    default:
        keep = ~0ULL;
        set = 0x2000000ULL;
    }
    control = set | (r4003c8 & keep);
}

void lpm_signal_group_22::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 r4003c8 = spe_reg(bit, 0x4003c8);
    spe_reg(bit, 0x4003c8) = r4003c8 & ~0xf0f0c018080ULL;
}

lpm_signal_group_22::~lpm_signal_group_22()
{
    detach();
}

class lpm_signal_group_21 : public lpm_signal_group {
public:
    lpm_signal_group_21(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_21();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_21::set(const lpm_signal_setting *s)
{
    return take(s, 1, 6);
}

void lpm_signal_group_21::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    unsigned char value = m_setting.m_value;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 off = (bit << 13) + 0x4003c8;
    u64 v = value;
    volatile u64 &control = reg(0x400880 + (bit << 13));
    u64 r400880 = control;
    u64 r4003c8 = reg(off);
    u64 keep, set;
    lpm_put(&keep, ~0ULL);
    lpm_put(&set, 0x2000000ULL);
    if (code == 1) {
        if ((bit & 1) == 0) {
            lpm_put(&keep, ~0xf000e000000ULL);
            lpm_put(&set, (v << 40) | 0x6000000ULL);
        } else {
            lpm_put(&keep, ~0xf0e000000ULL);
            lpm_put(&set, (v << 32) | 0xa000000ULL);
        }
    }
    control = r400880 | 0x800000ULL;
    reg(off) = (r4003c8 & keep) | set;
}

void lpm_signal_group_21::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    spe_reg(bit, 0x400880) = spe_reg(bit, 0x400880) & ~0x800000ULL;
    spe_reg(bit, 0x4003c8) = spe_reg(bit, 0x4003c8) & ~0xf0f0c000000ULL;
}

lpm_signal_group_21::~lpm_signal_group_21()
{
    detach();
}

class lpm_signal_group_20 : public lpm_signal_group {
public:
    lpm_signal_group_20(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_20();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_20::set(const lpm_signal_setting *s)
{
    return take(s, 3, 6);
}

void lpm_signal_group_20::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    unsigned char value = m_setting.m_value;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 off = (bit << 13) + 0x4003c8;
    u64 v = value;
    volatile u64 &control = reg(0x400880 + (bit << 13));
    u64 r400880 = control;
    u64 r4003c8 = reg(off);
    u64 keep = ~0ULL, set;
    lpm_put(&set, 0x2000000ULL);
    if (code == 3) {
        if ((bit & 1) == 0) {
            keep = ~0xf0e000000ULL;
            lpm_put(&set, (v << 32) | 0x6000000ULL);
        } else {
            keep = ~0xf000e000000ULL;
            lpm_put(&set, (v << 40) | 0xa000000ULL);
        }
    }
    control = r400880 | 0x800000ULL;
    reg(off) = (r4003c8 & keep) | set;
}

void lpm_signal_group_20::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    spe_reg(bit, 0x400880) = spe_reg(bit, 0x400880) & ~0x800000ULL;
    spe_reg(bit, 0x4003c8) = spe_reg(bit, 0x4003c8) & ~0xf0f0c000000ULL;
}

lpm_signal_group_20::~lpm_signal_group_20()
{
    detach();
}

class lpm_signal_group_19 : public lpm_signal_group {
public:
    lpm_signal_group_19(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_19();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_19::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_19::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    unsigned char value = m_setting.m_value;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 spe = (bit << 13) + 0x400000;
    u64 v = value;
    u64 r4003d0 = reg(spe + 0x3d0);
    volatile u64 &trace = reg(0x400580 + (bit << 13));
    u64 r400580 = trace;
    u64 r4003c8 = *(volatile u64 *)((spe + 0x3c8) + m_mmio_base);
    u64 select, keep, set;
    switch ((unsigned int)code) {
    case 3:
        if ((bit & 1) == 0) {
            keep = ~0xf0e000000ULL;
            lpm_put(&set, (v << 32) | 0x6000000ULL);
            select = 0x20000000ULL;
        } else {
            keep = ~0xf000e000000ULL;
            lpm_put(&set, (v << 40) | 0xa000000ULL);
            select = 0x20000000ULL;
        }
        break;
    case 1:
        if ((bit & 1) == 0) {
            keep = ~0xf000e000000ULL;
            lpm_put(&set, (v << 40) | 0x6000000ULL);
            select = 0x10000000ULL;
        } else {
            keep = ~0xf0e000000ULL;
            lpm_put(&set, (v << 32) | 0xa000000ULL);
            select = 0x10000000ULL;
        }
        break;
    default:
        keep = ~0ULL;
        lpm_put(&set, 0x2000000ULL);
        select = 0;
    }
    trace = r400580 | 0x10000000000ULL;
    reg(spe + 0x3c8) = (r4003c8 & keep) | set;
    reg(spe + 0x3d0) = select | (r4003d0 & ~0x30000000ULL);
}

void lpm_signal_group_19::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    spe_reg(bit, 0x400580) = spe_reg(bit, 0x400580) & ~0x10000000000ULL;
    spe_reg(bit, 0x4003c8) = spe_reg(bit, 0x4003c8) & ~0xf0f0c000000ULL;
    spe_reg(bit, 0x4003d0) = spe_reg(bit, 0x4003d0) & ~0x30000000ULL;
}

lpm_signal_group_19::~lpm_signal_group_19()
{
    detach();
}

class lpm_signal_group_18 : public lpm_signal_group {
public:
    lpm_signal_group_18(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_18();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_18::set(const lpm_signal_setting *s)
{
    return take_any(s);
}

void lpm_signal_group_18::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    u64 x08 = m_setting.m_x08;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 spe = (bit << 13) + 0x400000;
    u64 r401070 = reg(spe + 0x1070);
    u64 r4003c8 = reg(spe + 0x3c8);
    u64 off, keep, set;
    switch ((unsigned int)code) {
    case 0: off = spe + 0x1068; keep = ~0x20000ULL; lpm_put(&set, 0x2020000ULL); break;
    case 1: off = spe + 0x1060; keep = ~0x40000ULL; lpm_put(&set, 0x2040000ULL); break;
    case 2: off = spe + 0x1058; keep = ~0x80000ULL; lpm_put(&set, 0x2080000ULL); break;
    case 3: off = spe + 0x1050; keep = ~0x100000ULL; lpm_put(&set, 0x2100000ULL); break;
    default: off = 0; keep = ~0ULL; lpm_put(&set, 0x2000000ULL); break;
    }
    reg(off) = (reg(off) & 0) | x08;
    reg(spe + 0x1070) = (r401070 & ~0x8000ULL) | 0x8000ULL;
    reg(spe + 0x3c8) = (r4003c8 & keep) | set;
}

void lpm_signal_group_18::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 spe = bit << 13;
    u64 m;
    switch ((unsigned int)m_setting.m_code) {
    case 0: m = 0x20000ULL; break;
    case 1: m = 0x40000ULL; break;
    case 3: m = 0x100000ULL; break;
    case 2: m = 0x80000ULL; break;
    default: m = 0; break;
    }
    reg(spe + 0x401070) = reg(spe + 0x401070) & ~0x8000ULL;
    reg(spe + 0x4003c8) = reg(spe + 0x4003c8) & ~m;
}

lpm_signal_group_18::~lpm_signal_group_18()
{
    detach();
}

class lpm_signal_group_17 : public lpm_signal_group {
public:
    lpm_signal_group_17(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_17();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_17::set(const lpm_signal_setting *s)
{
    return take_any(s);
}

void lpm_signal_group_17::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    u64 x08 = m_setting.m_x08;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 spe = (bit << 13) + 0x400000;
    u64 r401070 = reg(spe + 0x1070);
    u64 r4003c8 = reg(spe + 0x3c8);
    u64 off, keep, set;
    switch ((unsigned int)code) {
    case 0: off = spe + 0x1040; keep = ~0x200000ULL; lpm_put(&set, 0x2200000ULL); break;
    case 1: off = spe + 0x1038; keep = ~0x400000ULL; lpm_put(&set, 0x2400000ULL); break;
    case 2: off = spe + 0x1030; keep = ~0x800000ULL; lpm_put(&set, 0x2800000ULL); break;
    case 3: off = spe + 0x1028; keep = ~0x1000000ULL; lpm_put(&set, 0x3000000ULL); break;
    default: off = 0; keep = ~0ULL; lpm_put(&set, 0x2000000ULL); break;
    }
    reg(off) = (reg(off) & 0) | x08;
    reg(spe + 0x1070) = (r401070 & ~0x8000ULL) | 0x8000ULL;
    reg(spe + 0x3c8) = (r4003c8 & keep) | set;
}

void lpm_signal_group_17::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 spe = bit << 13;
    u64 m;
    switch ((unsigned int)m_setting.m_code) {
    case 0: m = 0x200000ULL; break;
    case 1: m = 0x400000ULL; break;
    case 3: m = 0x1000000ULL; break;
    case 2: m = 0x800000ULL; break;
    default: m = 0; break;
    }
    reg(spe + 0x401070) = reg(spe + 0x401070) & ~0x8000ULL;
    reg(spe + 0x4003c8) = reg(spe + 0x4003c8) & ~m;
}

lpm_signal_group_17::~lpm_signal_group_17()
{
    detach();
}

class lpm_signal_group_16 : public lpm_signal_group {
public:
    lpm_signal_group_16(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_16();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_16::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_16::enable()
{
    u64 bit = m_setting.m_bit;
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    if (__builtin_expect(bit == -1, 0))
        return;
    u64 x20 = m_setting.m_x20;
    u64 spe = (bit << 13) + 0x400000;
    volatile u64 &event = reg(0x401048 + (bit << 13));
    u64 r401048 = event;
    u64 r401070 = reg(spe + 0x1070);
    u64 r4003c8 = reg(spe + 0x3c8);
    u64 r401400 = reg(spe + 0x1400);
    u64 select = 0;
    for (int i = 0; i < 4; i++) {
        if (__builtin_expect(((v >> i) & 1) != 0, 1))
            select |= 3UL << (i * 2);
    }
    u64 keep0, set0 = 0;
    u64 keep1, set1 = 0;
    lpm_put(&keep0, ~0ULL);
    lpm_put(&keep1, ~0ULL);
    if (code == 1) {
        if ((bit & 1) == 0) {
            lpm_put(&keep1, ~0xff00e000000ULL);
            select <<= 36;
            lpm_put(&keep0, ~0xffffffffULL);
            set1 = 0x6000000ULL;
            set0 = 16;
        } else {
            lpm_put(&keep1, ~0xffe000000ULL);
            select <<= 28;
            lpm_put(&keep0, ~0xffffffffULL);
            set1 = 0xa000000ULL;
            set0 = 16;
        }
    } else if (code == 3) {
        if ((bit & 1) == 0) {
            lpm_put(&keep1, ~0xffe000000ULL);
            select <<= 28;
            lpm_put(&keep0, ~0xffffffffULL);
            set1 = 0x6000000ULL;
            set0 = 4096;
        } else {
            lpm_put(&keep1, ~0xff00e000000ULL);
            select <<= 36;
            lpm_put(&keep0, ~0xffffffffULL);
            set1 = 0xa000000ULL;
            set0 = 4096;
        }
    }
    event = set0 | (r401048 & keep0);
    u64 bits = select | set1 | 0x2000000ULL;
    reg(spe + 0x3c8) = (r4003c8 & keep1) | bits;
    reg(spe + 0x1070) = (r401070 & ~0x8fffULL) | (((x20 >> 32) & 0xfffULL) | 0x8000ULL);
    reg(spe + 0x1400) = (x20 & 0xffffffffULL) | (r401400 & ~0xffffffffULL);
}

void lpm_signal_group_16::disable()
{
    u64 bit = m_setting.m_bit;
    if (__builtin_expect(bit == -1, 0))
        return;
    spe_reg(bit, 0x401400) = spe_reg(bit, 0x401400) & ~0xffffffffULL;
    spe_reg(bit, 0x401070) = spe_reg(bit, 0x401070) & ~0x8000ULL;
    spe_reg(bit, 0x4003c8) = spe_reg(bit, 0x4003c8) & ~0xffffc000000ULL;
    spe_reg(bit, 0x401048) = spe_reg(bit, 0x401048) & ~0xffffffffULL;
}

lpm_signal_group_16::~lpm_signal_group_16()
{
    detach();
}

class lpm_signal_group_15 : public lpm_signal_group {
public:
    lpm_signal_group_15(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_15();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_15::set(const lpm_signal_setting *s)
{
    return take(s, 3, 6);
}

void lpm_signal_group_15::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500858 = reg(0x500858);
    u64 r500a58 = reg(0x500a58);
    u64 r500a60 = reg(0x500a60);
    u64 v500a60, v500a58, v500858;
    if (code == 3) {
        v500858 = r500858 | 0x4ULL;
        v500a60 = (r500a60 & ~0x7e00000000000000ULL) | 0x200000000000000ULL;
        v500a58 = (r500a58 & ~0x8000000000000000ULL) | 0x8000000000000000ULL;
    } else {
        v500858 = 0x4ULL;
        v500a60 = 0;
        v500a58 = 0;
    }
    reg(0x500858) = v500858;
    reg(0x500a60) = v500a60;
    reg(0x500a58) = v500a58;
}

void lpm_signal_group_15::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500a58) = reg(0x500a58) & ~0x8000000000000000ULL;
    reg(0x500a60) = reg(0x500a60) & ~0x7e00000000000000ULL;
    reg(0x500858) = reg(0x500858);
}

lpm_signal_group_15::~lpm_signal_group_15()
{
    detach();
}

class lpm_signal_group_14 : public lpm_signal_group {
public:
    lpm_signal_group_14(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_14();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_14::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_14::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500838 = reg(0x500838);
    u64 r500858 = reg(0x500858);
    u64 v500858, v500838;
    if (code == 1) {
        v500838 = (r500838 & ~0x1fULL) | 0x3ULL;
        v500858 = (r500858 & ~0xffffdULL) | 0x5ULL;
    } else if (code == 3) {
        v500838 = (r500838 & ~0x1fULL) | 0x3ULL;
        v500858 = (r500858 & ~0xffffeULL) | 0x6ULL;
    } else {
        v500838 = 0;
        v500858 = 0x4ULL;
    }
    reg(0x500838) = v500838;
    reg(0x500858) = v500858;
}

void lpm_signal_group_14::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500858) = reg(0x500858) & ~0xffffbULL;
    reg(0x500838) = reg(0x500838) & ~0x1fULL;
}

lpm_signal_group_14::~lpm_signal_group_14()
{
    detach();
}

class lpm_signal_group_13 : public lpm_signal_group {
public:
    lpm_signal_group_13(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_13();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_13::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_13::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500838 = reg(0x500838);
    u64 r500858 = reg(0x500858);
    u64 v500838, v500858;
    if (code == 1) {
        v500838 = (r500838 & ~0x1fULL) | 0x5ULL;
        v500858 = (r500858 & ~0xffffdULL) | 0x5ULL;
    } else if (code == 3) {
        v500838 = (r500838 & ~0x1fULL) | 0x5ULL;
        v500858 = (r500858 & ~0xffffeULL) | 0x6ULL;
    } else {
        v500838 = 0;
        v500858 = 0x4ULL;
    }
    reg(0x500838) = v500838;
    reg(0x500858) = v500858;
}

void lpm_signal_group_13::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500858) = reg(0x500858) & ~0xffffbULL;
    reg(0x500838) = reg(0x500838) & ~0x1fULL;
}

lpm_signal_group_13::~lpm_signal_group_13()
{
    detach();
}

class lpm_signal_group_8 : public lpm_signal_group {
public:
    lpm_signal_group_8(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_8();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_8::set(const lpm_signal_setting *s)
{
    return take(s, 1, 6);
}

void lpm_signal_group_8::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500858 = reg(0x500858);
    u64 r500b58 = reg(0x500b58);
    u64 v500858, v500b58;
    if (code == 1) {
        v500858 = r500858 | 0x4ULL;
        v500b58 = (r500b58 & ~0xe000000000000000ULL) | 0xc000000000000000ULL;
        reg(0x500858) |= 0x4ULL;
        reg(0x500b58) = v500b58;
    } else {
        v500858 = 0;
        v500b58 = 0;
    }
    reg(0x500858) = v500858;
    reg(0x500b58) = v500b58;
}

void lpm_signal_group_8::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500b58) = reg(0x500b58) & ~0xe000000000000000ULL;
    reg(0x500858) = reg(0x500858);
}

lpm_signal_group_8::~lpm_signal_group_8()
{
    detach();
}

class lpm_signal_group_12 : public lpm_signal_group {
public:
    lpm_signal_group_12(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_12();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_12::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_12::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500838 = reg(0x500838);
    u64 r500858 = reg(0x500858);
    u64 v500838, v500858;
    if (code == 1) {
        v500838 = (r500838 & ~0x1fULL) | 0x9ULL;
        v500858 = (r500858 & ~0xffffdULL) | 0x5ULL;
    } else if (code == 3) {
        v500838 = (r500838 & ~0x1fULL) | 0x9ULL;
        v500858 = (r500858 & ~0xffffeULL) | 0x6ULL;
    } else {
        v500838 = 0;
        v500858 = 0x4ULL;
    }
    reg(0x500838) = v500838;
    reg(0x500858) = v500858;
}

void lpm_signal_group_12::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500858) = reg(0x500858) & ~0xffffbULL;
    reg(0x500838) = reg(0x500838) & ~0x1fULL;
}

lpm_signal_group_12::~lpm_signal_group_12()
{
    detach();
}

class lpm_signal_group_11 : public lpm_signal_group {
public:
    lpm_signal_group_11(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_11();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_11::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_11::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500838 = reg(0x500838);
    u64 r500858 = reg(0x500858);
    u64 v500838, v500858;
    if (code == 1) {
        v500838 = (r500838 & ~0x1fULL) | 0x11ULL;
        v500858 = (r500858 & ~0xffffdULL) | 0x5ULL;
    } else if (code == 3) {
        v500838 = (r500838 & ~0x1fULL) | 0x11ULL;
        v500858 = (r500858 & ~0xffffeULL) | 0x6ULL;
    } else {
        v500838 = 0;
        v500858 = 0x4ULL;
    }
    reg(0x500838) = v500838;
    reg(0x500858) = v500858;
}

void lpm_signal_group_11::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500858) = reg(0x500858) & ~0xffffbULL;
    reg(0x500838) = reg(0x500838) & ~0x1fULL;
}

lpm_signal_group_11::~lpm_signal_group_11()
{
    detach();
}

class lpm_signal_group_10 : public lpm_signal_group {
public:
    lpm_signal_group_10(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_10();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_10::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_10::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500958 = reg(0x500958);
    u64 r500960 = reg(0x500960);
    u64 v500960, v500958;
    switch (code) {
    case 3:
        v500960 = (r500960 & ~0xffff00000000ULL) | 0x800000000000ULL;
        v500958 = (r500958 & ~0xac00000000000000ULL) | 0x8c00000000000000ULL;
        break;
    case 1:
        v500960 = (r500960 & ~0xffff00000000ULL) | 0x800000000000ULL;
        v500958 = (r500958 & ~0x5c00000000000000ULL) | 0x4c00000000000000ULL;
        break;
    default:
        v500960 = 0;
        v500958 = 0x400000000000000ULL;
    }
    reg(0x500960) = v500960;
    reg(0x500958) = v500958;
}

void lpm_signal_group_10::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500958) = reg(0x500958) & ~0xf800000000000000ULL;
    reg(0x500960) = reg(0x500960) & ~0xffff00000000ULL;
}

lpm_signal_group_10::~lpm_signal_group_10()
{
    detach();
}

class lpm_signal_group_9 : public lpm_signal_group {
public:
    lpm_signal_group_9(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_9();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_9::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_9::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    unsigned char code = m_setting.m_code;
    u64 r500858 = reg(0x500858);
    u64 r500958 = reg(0x500958);
    u64 r500960 = reg(0x500960);
    u64 v500960, v500958, v500858;
    switch (code) {
    case 3:
        v500858 = r500858 | 0x4ULL;
        v500960 = (r500960 & ~0xffff00000000ULL) | 0x800000000000ULL;
        v500958 = (r500958 & ~0xac00000000000000ULL) | 0x2c00000000000004ULL;
        break;
    case 1:
        v500858 = r500858 | 0x4ULL;
        v500960 = (r500960 & ~0xffff00000000ULL) | 0x800000000000ULL;
        v500958 = (r500958 & ~0x5c00000000000000ULL) | 0x1c00000000000004ULL;
        break;
    default:
        v500858 = 0x4ULL;
        v500960 = 0;
        v500958 = 0x4ULL;
    }
    reg(0x500858) = v500858;
    reg(0x500960) = v500960;
    reg(0x500958) = v500958;
}

void lpm_signal_group_9::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    reg(0x500958) = reg(0x500958) & ~0xfc00000000000000ULL;
    reg(0x500960) = reg(0x500960) & ~0xffff00000000ULL;
    reg(0x500858) = reg(0x500858);
}

lpm_signal_group_9::~lpm_signal_group_9()
{
    detach();
}

class lpm_signal_group_52 : public lpm_signal_group {
public:
    lpm_signal_group_52(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_52();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_52::set(const lpm_signal_setting *s)
{
    return take_whole(s);
}

void lpm_signal_group_52::enable()
{
    u64 r50a238 = reg(0x50a238);
    u64 r50a088 = reg(0x50a088);
    u64 r50a048 = reg(0x50a048);
    u64 r50a220 = reg(0x50a220);
    u64 sel;
    switch (m_setting.m_code) {
    case 3: sel = 0x40000000ULL; break;
    case 1: sel = 0x80000000ULL; break;
    default: sel = 0; break;
    }
    reg(0x50a238) = (r50a238 & ~0xc0000000ULL) | sel;
    reg(0x50a088) = 0xfdffffffffffffffULL;
    reg(0x50a048) = (r50a048 & ~0xffffffff00000000ULL) | 0xfdffffff00000000ULL;
    reg(0x50a220) = 0xffffffffffffffffULL;
}

void lpm_signal_group_52::disable()
{
    reg(0x50a238) = reg(0x50a238) & ~0xc0000000ULL;
    reg(0x50a088) = reg(0x50a088) & ~0xffffffffffffffffULL;
    reg(0x50a048) = reg(0x50a048) & ~0xffffffff00000000ULL;
    reg(0x50a220) = reg(0x50a220) & ~0xffffffffffffffffULL;
}

lpm_signal_group_52::~lpm_signal_group_52()
{
    detach();
}

class lpm_signal_group_51 : public lpm_signal_group {
public:
    lpm_signal_group_51(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_51();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_51::set(const lpm_signal_setting *s)
{
    return take_whole(s);
}

void lpm_signal_group_51::enable()
{
    u64 r50a238 = reg(0x50a238);
    u64 r50a088 = reg(0x50a088);
    u64 r50a048 = reg(0x50a048);
    u64 r50a220 = reg(0x50a220);
    u64 sel;
    switch (m_setting.m_code) {
    case 3: sel = 0x40000000ULL; break;
    case 1: sel = 0x80000000ULL; break;
    default: sel = 0; break;
    }
    reg(0x50a238) = (r50a238 & ~0xc0000000ULL) | sel;
    reg(0x50a088) = 0xffffffffffffffffULL;
    reg(0x50a048) = (r50a048 & ~0xffffffff00000000ULL) | 0xffffffff00000000ULL;
    reg(0x50a220) = 0;
}

void lpm_signal_group_51::disable()
{
    reg(0x50a238) = reg(0x50a238) & ~0xc0000000ULL;
    reg(0x50a088) = reg(0x50a088) & ~0xffffffffffffffffULL;
    reg(0x50a048) = reg(0x50a048) & ~0xffffffff00000000ULL;
    reg(0x50a220) = reg(0x50a220) & ~0xffffffffffffffffULL;
}

lpm_signal_group_51::~lpm_signal_group_51()
{
    detach();
}

class lpm_signal_group_50 : public lpm_signal_group {
public:
    lpm_signal_group_50(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_50();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_50::set(const lpm_signal_setting *s)
{
    return take_whole(s);
}

void lpm_signal_group_50::enable()
{
    u64 r50a238 = reg(0x50a238);
    u64 r50a1c8 = reg(0x50a1c8);
    u64 r50a048 = reg(0x50a048);
    u64 r50a228 = reg(0x50a228);
    u64 sel;
    switch (m_setting.m_code) {
    case 3: sel = 0x80000000ULL; break;
    case 1: sel = 0x40000000ULL; break;
    default: sel = 0; break;
    }
    reg(0x50a238) = (r50a238 & ~0xc0000000ULL) | sel;
    reg(0x50a1c8) = 0xffffffffffffffffULL;
    reg(0x50a048) = (r50a048 & ~0xffffffff00000000ULL) | 0xffffffff00000000ULL;
    reg(0x50a228) = 0xffffffffffffffffULL;
}

void lpm_signal_group_50::disable()
{
    reg(0x50a238) = reg(0x50a238) & ~0xc0000000ULL;
    reg(0x50a1c8) = reg(0x50a1c8) & ~0xffffffffffffffffULL;
    reg(0x50a048) = reg(0x50a048) & ~0xffffffff00000000ULL;
    reg(0x50a228) = reg(0x50a228) & ~0xffffffffffffffffULL;
}

lpm_signal_group_50::~lpm_signal_group_50()
{
    detach();
}

class lpm_signal_group_30 : public lpm_signal_group {
public:
    lpm_signal_group_30(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_30();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_30::set(const lpm_signal_setting *s)
{
    unsigned char nibble = m_group > 39 ? 1 : 3;
    return take_one(s, nibble);
}

void lpm_signal_group_30::enable()
{
    u64 dead = reg(0x50aff0);
    unsigned char code = m_setting.m_code;
    u64 bits = (u64)m_setting.m_value << (m_group > 39 ? 14 : 22);
    (void)dead;
    if (code == 1 || code == 3)
        reg(0x50aff0) = bits | lpm_group30_select[m_group - 30];
    else
        reg(0x50aff0) = 0;

}

void lpm_signal_group_30::disable()
{
    u64 dead = reg(0x50aff0);
    (void)dead;
    reg(0x50aff0) = 0;
}

lpm_signal_group_30::~lpm_signal_group_30()
{
    detach();
}

class lpm_signal_group_25 : public lpm_signal_group {
public:
    lpm_signal_group_25(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_25();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_25::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_25::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = m_setting.m_value;
    volatile u64 &control = reg(0x511808);
    u64 r511808 = control;
    u64 keep, set;
    switch (code) {
    case 3:
        lpm_put(&keep, ~0xf000bc0000000000ULL);
        set = v << 60;
        break;
    case 1:
        lpm_put(&keep, ~0xf0bc0000000000ULL);
        set = v << 52;
        break;
    default:
        lpm_put(&keep, ~0ULL);
        set = 0;
    }
    control = set | (r511808 & keep);
}

void lpm_signal_group_25::disable()
{
    u64 r511808 = reg(0x511808);
    reg(0x511808) = r511808 & ~0xf0f0bc0000000000ULL;
}

lpm_signal_group_25::~lpm_signal_group_25()
{
    detach();
}

class lpm_signal_group_26 : public lpm_signal_group {
public:
    lpm_signal_group_26(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_26();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_26::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_26::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = (u64)m_setting.m_value << 52;
    if (code == 1) {
        reg(0x511868) = (reg(0x511868) & ~0xf0f0000000000000ULL) | v | 0x6000000000000000ULL;
    } else {
        if (code != 3) {
        } else {
            reg(0x511860) = (reg(0x511860) & ~0xf0f0000000000000ULL) | v | 0x5000000000000000ULL;
        }
    }
}

void lpm_signal_group_26::disable()
{
    u64 off;
    switch (m_setting.m_code) {
    case 3: off = 0x511860; break;
    case 1: off = 0x511868; break;
    default: off = 0; break;
    }
    reg(off) &= ~0xf0f0000000000000ULL;
}

lpm_signal_group_26::~lpm_signal_group_26()
{
    detach();
}

class lpm_signal_group_29 : public lpm_signal_group {
public:
    lpm_signal_group_29(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_29();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_29::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_29::enable()
{
    unsigned char code = m_setting.m_code;
    u64 bits = ((u64)m_setting.m_value << 52) | 0xf000000000000000ULL;
    if (code == 1) {
        reg(0x511868) = (reg(0x511868) & ~0xf0f0000000000000ULL) | bits;
    } else {
        if (code != 3) {
        } else {
            reg(0x511860) = (reg(0x511860) & ~0xf0f0000000000000ULL) | bits;
        }
    }
}

void lpm_signal_group_29::disable()
{
    u64 off;
    switch (m_setting.m_code) {
    case 3: off = 0x511860; break;
    case 1: off = 0x511868; break;
    default: off = 0; break;
    }
    reg(off) &= ~0xf0f0000000000000ULL;
}

lpm_signal_group_29::~lpm_signal_group_29()
{
    detach();
}

class lpm_signal_group_28 : public lpm_signal_group {
public:
    lpm_signal_group_28(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_28();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_28::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_28::enable()
{
    unsigned char code = m_setting.m_code;
    u64 bits = ((u64)m_setting.m_value << 52) | 0xe000000000000000ULL;
    if (code == 1) {
        reg(0x511868) = (reg(0x511868) & ~0xf0f0000000000000ULL) | bits;
    } else {
        if (code != 3) {
        } else {
            reg(0x511860) = (reg(0x511860) & ~0xf0f0000000000000ULL) | bits;
        }
    }
}

void lpm_signal_group_28::disable()
{
    u64 off;
    switch (m_setting.m_code) {
    case 3: off = 0x511860; break;
    case 1: off = 0x511868; break;
    default: off = 0; break;
    }
    reg(off) &= ~0xf0f0000000000000ULL;
}

lpm_signal_group_28::~lpm_signal_group_28()
{
    detach();
}

class lpm_signal_group_27 : public lpm_signal_group {
public:
    lpm_signal_group_27(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_27();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_27::set(const lpm_signal_setting *s)
{
    return take(s, 3, 1);
}

void lpm_signal_group_27::enable()
{
    unsigned char code = m_setting.m_code;
    u64 v = (u64)m_setting.m_value << 52;
    if (code == 1) {
        reg(0x511868) = (reg(0x511868) & ~0xf0f0000000000000ULL) | v | 0x5000000000000000ULL;
    } else {
        if (code != 3) {
        } else {
            reg(0x511860) = (reg(0x511860) & ~0xf0f0000000000000ULL) | v | 0x6000000000000000ULL;
        }
    }
}

void lpm_signal_group_27::disable()
{
    u64 off;
    switch (m_setting.m_code) {
    case 3: off = 0x511860; break;
    case 1: off = 0x511868; break;
    default: off = 0; break;
    }
    reg(off) &= ~0xf0f0000000000000ULL;
}

lpm_signal_group_27::~lpm_signal_group_27()
{
    detach();
}

class lpm_signal_group_4 : public lpm_signal_group {
public:
    lpm_signal_group_4(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_4();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_4::set(const lpm_signal_setting *s)
{
    return take(s, 3, 2);
}

void lpm_signal_group_4::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    u64 value, mask;
    u64 v = m_setting.m_value;
    switch (m_setting.m_code) {
    case 3:
        value = (v << 28) | 0x100180008ULL;
        mask = 0x1f038402cULL;
        break;
    case 2:
        value = (v << 24) | 0x100010002ULL;
        mask = 0x10f074023ULL;
        break;
    default:
        value = 0;
        mask = 0;
    }
    u64 hid1 = modify_hid1(value, mask);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);

}

void lpm_signal_group_4::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    lpar_ppe *ppe = (lpar_ppe *)m_setting.m_x30;
    ppe->set_hid1_low(modify_hid1(0, 0x1ff000000ULL));
    u64 hid6 = modify_hid6(0, 0x20000000000000ULL);
    lpm_mtspr_hid6(hid6);
    ppe->set_hid6_high(hid6);
}

lpm_signal_group_4::~lpm_signal_group_4()
{
    detach();
}

class lpm_signal_group_6 : public lpm_signal_group {
public:
    lpm_signal_group_6(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_6();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_6::set(const lpm_signal_setting *s)
{
    u64 status = take_any(s);
    if (status != 0)
        return status;
    if (__builtin_expect(s->m_x08 - 1 > 1, 0))
        return LPM_SIGNAL_BAD_UNIT;
    return 0;
}

void lpm_signal_group_6::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    long i = 3 - (long)m_setting.m_code;
    u64 trigger = lpm_signal_mfspr_trigger() & ~lpm_group6_trigger_mask[i];
    u64 hid1 = modify_hid1(((const u64 *)lpm_group6_hid1_value)[((m_setting.m_x08 - 1) << 2) + i], lpm_group6_hid1_mask[i]);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);
    lpm_signal_mtspr_trigger(trigger);

}

void lpm_signal_group_6::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    u64 i = 3 - (u64)m_setting.m_code;
    u64 trigger = lpm_signal_mfspr_trigger() & ~lpm_group6_trigger_mask[i];
    u64 hid1 = modify_hid1(0, lpm_group6_hid1_mask[i]);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);
    lpm_signal_mtspr_trigger(trigger);
}

lpm_signal_group_6::~lpm_signal_group_6()
{
    detach();
}

class lpm_signal_group_7 : public lpm_signal_group {
public:
    lpm_signal_group_7(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_7();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_7::set(const lpm_signal_setting *s)
{
    u64 status = take_any(s);
    if (status != 0)
        return status;
    if (__builtin_expect(s->m_x08 - 1 > 3, 0))
        return LPM_SIGNAL_BAD_UNIT;
    return 0;
}

void lpm_signal_group_7::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    long i = 3 - (long)m_setting.m_code;
    u64 trigger = (lpm_signal_mfspr_trigger() & ~lpm_group7_trigger_mask[i])
                  | ((const u64 *)lpm_group7_trigger_value)[((m_setting.m_x08 - 1) << 2) + i];
    u64 hid1 = modify_hid1(0x100000000ULL, lpm_group7_hid1_mask[i]);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);
    lpm_signal_mtspr_trigger(trigger);

}

void lpm_signal_group_7::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    u64 i = 3 - (u64)m_setting.m_code;
    u64 trigger = lpm_signal_mfspr_trigger() & ~lpm_group7_trigger_mask[i];
    u64 hid1 = modify_hid1(0, lpm_group7_hid1_mask[i]);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);
    lpm_signal_mtspr_trigger(trigger);
}

lpm_signal_group_7::~lpm_signal_group_7()
{
    detach();
}

class lpm_signal_group_1 : public lpm_signal_group {
public:
    lpm_signal_group_1(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_1();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_1::set(const lpm_signal_setting *s)
{
    return take(s, 3, 2);
}

void lpm_signal_group_1::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    u64 value, mask;
    u64 v = m_setting.m_value;
    switch (m_setting.m_code) {
    case 3:
        value = (v << 28) | 0x100400000ULL;
        mask = 0x1f0c0802cULL;
        break;
    case 2:
        value = (v << 24) | 0x100400001ULL;
        mask = 0x10fc08023ULL;
        break;
    default:
        value = 0;
    }
    u64 hid1 = modify_hid1(value, mask);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);

}

void lpm_signal_group_1::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    lpar_ppe *ppe = (lpar_ppe *)m_setting.m_x30;
    ppe->set_hid1_low(modify_hid1(0, 0x1ff000000ULL));
    u64 hid6 = modify_hid6(0, 0x20000000000000ULL);
    lpm_mtspr_hid6(hid6);
    ppe->set_hid6_high(hid6);
}

lpm_signal_group_1::~lpm_signal_group_1()
{
    detach();
}

class lpm_signal_group_3 : public lpm_signal_group {
public:
    lpm_signal_group_3(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_3();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_3::set(const lpm_signal_setting *s)
{
    return take(s, 3, 2);
}

void lpm_signal_group_3::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    u64 value, mask;
    u64 v = m_setting.m_value;
    switch (m_setting.m_code) {
    case 3:
        value = (v << 28) | 0x100080008ULL;
        mask = 0x1f038402cULL;
        break;
    case 2:
        value = (v << 24) | 0x100030002ULL;
        mask = 0x10f074023ULL;
        break;
    default:
        value = 0;
        mask = 0;
    }
    u64 hid1 = modify_hid1(value, mask);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);

}

void lpm_signal_group_3::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    lpar_ppe *ppe = (lpar_ppe *)m_setting.m_x30;
    ppe->set_hid1_low(modify_hid1(0, 0x1ff000000ULL));
    u64 hid6 = modify_hid6(0, 0x20000000000000ULL);
    lpm_mtspr_hid6(hid6);
    ppe->set_hid6_high(hid6);
}

lpm_signal_group_3::~lpm_signal_group_3()
{
    detach();
}

class lpm_signal_group_2 : public lpm_signal_group {
public:
    lpm_signal_group_2(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_2();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_2::set(const lpm_signal_setting *s)
{
    return take(s, 3, 2);
}

void lpm_signal_group_2::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    u64 value, mask;
    u64 v = m_setting.m_value;
    switch (m_setting.m_code) {
    case 3:
        value = (v << 28) | 0x100400004ULL;
        mask = 0x1f0c0802cULL;
        break;
    case 2:
        value = (v << 24) | 0x100400000ULL;
        mask = 0x10fc08023ULL;
        break;
    default:
        value = 0;
        mask = 0;
    }
    u64 hid1 = modify_hid1(value, mask);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);

}

void lpm_signal_group_2::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    lpar_ppe *ppe = (lpar_ppe *)m_setting.m_x30;
    ppe->set_hid1_low(modify_hid1(0, 0x1ff000000ULL));
    u64 hid6 = modify_hid6(0, 0x20000000000000ULL);
    lpm_mtspr_hid6(hid6);
    ppe->set_hid6_high(hid6);
}

lpm_signal_group_2::~lpm_signal_group_2()
{
    detach();
}

class lpm_signal_group_5 : public lpm_signal_group {
public:
    lpm_signal_group_5(u64 group, u64 mmio_base) : lpm_signal_group(group, mmio_base) { }
    ~lpm_signal_group_5();
    u64 set(const lpm_signal_setting *s);
    void enable();
    void disable();
};

u64 lpm_signal_group_5::set(const lpm_signal_setting *s)
{
    return take(s, 3, 6);
}

void lpm_signal_group_5::enable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    u64 value = 0, mask = 0, value6 = 0, mask6 = 0;
    unsigned char v = m_setting.m_value;
    if (m_setting.m_code == 3) {
        value = ((u64)v << 28) | 0x1f0000020ULL;
        mask = 0x1f0000020ULL;
        value6 = 0x1100000000000000ULL;
        mask6 = 0xff20000000000000ULL;
    }
    u64 hid1 = modify_hid1(value, mask);
    ((lpar_ppe *)m_setting.m_x30)->set_hid1_low(hid1);
    u64 hid6 = modify_hid6(value6, mask6);
    ((lpar_ppe *)m_setting.m_x30)->set_hid6_high(hid6);

}

void lpm_signal_group_5::disable()
{
    if (__builtin_expect(m_setting.m_bit == -1, 0))
        return;
    lpar_ppe *ppe = (lpar_ppe *)m_setting.m_x30;
    ppe->set_hid1_low(modify_hid1(0, 0x1ff000000ULL));
    u64 hid6 = modify_hid6(0, 0x20000000000000ULL);
    lpm_mtspr_hid6(hid6);
    ppe->set_hid6_high(hid6);
}

lpm_signal_group_5::~lpm_signal_group_5()
{
    detach();
}

lpm_signal_group *make_lpm_signal_group(u64 *status, u64 group, u64 mmio_base)
{
    lpm_signal_group *p;

    *status = 0;

    switch (group) {
    case 1:
        p = new (std::nothrow) lpm_signal_group_1(group, mmio_base);
        break;
    case 2:
        p = new (std::nothrow) lpm_signal_group_2(group, mmio_base);
        break;
    case 3:
        p = new (std::nothrow) lpm_signal_group_3(group, mmio_base);
        break;
    case 4:
        p = new (std::nothrow) lpm_signal_group_4(group, mmio_base);
        break;
    case 5:
        p = new (std::nothrow) lpm_signal_group_5(group, mmio_base);
        break;
    case 6:
        p = new (std::nothrow) lpm_signal_group_6(group, mmio_base);
        break;
    case 7:
        p = new (std::nothrow) lpm_signal_group_7(group, mmio_base);
        break;
    case 8:
        p = new (std::nothrow) lpm_signal_group_8(group, mmio_base);
        break;
    case 9:
        p = new (std::nothrow) lpm_signal_group_9(group, mmio_base);
        break;
    case 10:
        p = new (std::nothrow) lpm_signal_group_10(group, mmio_base);
        break;
    case 11:
        p = new (std::nothrow) lpm_signal_group_11(group, mmio_base);
        break;
    case 12:
        p = new (std::nothrow) lpm_signal_group_12(group, mmio_base);
        break;
    case 13:
        p = new (std::nothrow) lpm_signal_group_13(group, mmio_base);
        break;
    case 14:
        p = new (std::nothrow) lpm_signal_group_14(group, mmio_base);
        break;
    case 15:
        p = new (std::nothrow) lpm_signal_group_15(group, mmio_base);
        break;
    case 16:
        p = new (std::nothrow) lpm_signal_group_16(group, mmio_base);
        break;
    case 17:
        p = new (std::nothrow) lpm_signal_group_17(group, mmio_base);
        break;
    case 18:
        p = new (std::nothrow) lpm_signal_group_18(group, mmio_base);
        break;
    case 19:
        p = new (std::nothrow) lpm_signal_group_19(group, mmio_base);
        break;
    case 20:
        p = new (std::nothrow) lpm_signal_group_20(group, mmio_base);
        break;
    case 21:
        p = new (std::nothrow) lpm_signal_group_21(group, mmio_base);
        break;
    case 22:
        p = new (std::nothrow) lpm_signal_group_22(group, mmio_base);
        break;
    case 23:
        p = new (std::nothrow) lpm_signal_group_23(group, mmio_base);
        break;
    case 24:
        p = new (std::nothrow) lpm_signal_group_24(group, mmio_base);
        break;
    case 25:
        p = new (std::nothrow) lpm_signal_group_25(group, mmio_base);
        break;
    case 26:
        p = new (std::nothrow) lpm_signal_group_26(group, mmio_base);
        break;
    case 27:
        p = new (std::nothrow) lpm_signal_group_27(group, mmio_base);
        break;
    case 28:
        p = new (std::nothrow) lpm_signal_group_28(group, mmio_base);
        break;
    case 29:
        p = new (std::nothrow) lpm_signal_group_29(group, mmio_base);
        break;
    case 30:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 31:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 32:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 33:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 34:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 35:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 36:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 37:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 38:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 39:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 40:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 41:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 42:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 43:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 44:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 45:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 46:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 47:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 48:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 49:
        p = new (std::nothrow) lpm_signal_group_30(group, mmio_base);
        break;
    case 50:
        p = new (std::nothrow) lpm_signal_group_50(group, mmio_base);
        break;
    case 51:
        p = new (std::nothrow) lpm_signal_group_51(group, mmio_base);
        break;
    case 52:
        p = new (std::nothrow) lpm_signal_group_52(group, mmio_base);
        break;
    case 53:
        p = new (std::nothrow) lpm_signal_group_53(group, mmio_base);
        break;
    case 54:
        p = new (std::nothrow) lpm_signal_group_54(group, mmio_base);
        break;
    case 55:
        p = new (std::nothrow) lpm_signal_group_55(group, mmio_base);
        break;
    case 56:
        p = new (std::nothrow) lpm_signal_group_56(group, mmio_base);
        break;
    case 57:
        p = new (std::nothrow) lpm_signal_group_57(group, mmio_base);
        break;
    case 58:
        p = new (std::nothrow) lpm_signal_group_58(group, mmio_base);
        break;
    case 59:
        p = new (std::nothrow) lpm_signal_group_59(group, mmio_base);
        break;
    case 60:
        p = new (std::nothrow) lpm_signal_group_60(group, mmio_base);
        break;
    default:
        *status = 3;
        p = 0;
        break;
    }
    return p;
}
