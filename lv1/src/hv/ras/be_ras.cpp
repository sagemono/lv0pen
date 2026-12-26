#define BE_RAS_UNIT
#include "hvcall.h"
#include "console.h"
#include "loader_param.h"
#include "cellos_std.h"
#include "be_ras.h"

struct be_node_info {
    char pad0[8];
    u64 regs;
};
unsigned long sub_2BF2EC();
be_node_info *sub_2BF324(unsigned int node);

bool param_get(loader_param_table *t, const char *name, u64 *value)
    __asm__("_Z16loader_param_getP18loader_param_tablePKcPm");

static inline volatile u64 &reg64(u64 regs, u64 off)
{
    return *(volatile u64 *)(regs + off);
}
static inline volatile u32 &reg32(u64 regs, u64 off)
{
    return *(volatile u32 *)(regs + off);
}

#define print_reg(name, off, v)         \
    do {                                \
        console_puts(name);             \
        g_console.set_base(16);         \
        put_long(off);                  \
        console_puts("): 0x");          \
        put_long(v);                    \
        console_puts("\n");             \
    } while (0)

static inline u64 param_or(const char *name, u64 dflt)
{
    u64 v = 0;
    if (__builtin_expect(param_get(loader_params(), name, &v), 0))
        return v;
    return dflt;
}

inline fir_unit::fir_unit(unsigned int node) : m_node(node), m_regs(sub_2BF324(node)->regs) { }

class ras_global_fir : public fir_unit {
public:
    ras_global_fir(unsigned int node) : fir_unit(node) { }
    void init();
    void detect();
    void dump();
};

class l2_fir : public fir_unit {
public:
    l2_fir(unsigned int node) : fir_unit(node) { }
    void init();
    void detect();
    void dump();
};

class biu_fir : public fir_unit {
public:
    biu_fir(unsigned int node) : fir_unit(node) { }
    void init();
    void detect();
    void dump();
};

class spu_fir : public fir_unit {
public:
    unsigned int m_index;

    spu_fir(unsigned int node, unsigned int index) : fir_unit(node), m_index(index) { }
    u64 base() const { return (u64)m_index << 13; }
    void init();
    void detect();
    void dump();
};

class ciu_fir : public fir_unit {
public:
    ciu_fir(unsigned int node) : fir_unit(node) { }
    void init();
    void detect();
    void dump();
};

class mic_fir : public fir_unit {
public:
    mic_fir(unsigned int node) : fir_unit(node) { }
    void init();
    void detect();
    void dump();
};

class ioc_fir : public fir_unit {
public:
    ioc_fir(unsigned int node) : fir_unit(node) { }
    void init();
    void detect();
    void dump();
};

void ras_global_fir::init()
{
    u64 ee = 0;
    u32 v = (u32)-1;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.ras_ee", &ee), 0))
        v = ee;
    reg32(m_regs, 0x509C20) = v;
}

void l2_fir::init()
{
    u64 em = 0, ee = 0;
    u64 m = 0;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.l2_em", &em), 0))
        m = em;
    u64 e = 0xEFF81;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.l2_ee", &ee), 0))
        e = ee;
    reg64(m_regs, 0x500848) |= 4;
    reg64(m_regs, 0x500828) = -1;
    reg64(m_regs, 0x500818) = m;
    reg64(m_regs, 0x500830) = e;
}

void biu_fir::init()
{
    u64 em = 0, ee = 0;
    u64 m = 0;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.biu_em", &em), 0))
        m = em;
    u64 e = 0xFF;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.biu_ee", &ee), 0))
        e = ee;
    reg64(m_regs, 0x500B28) = -1;
    reg64(m_regs, 0x500B18) = m;
    reg64(m_regs, 0x500B30) = e;
}

void spu_fir::init()
{
    char em_name[] = "be.0.fir.spu0_em";
    char ee_name[] = "be.0.fir.spu0_ee";
    u64 em = 0, ee = 0;
    em_name[12] += m_index;
    ee_name[12] += m_index;
    u64 m = 0x1BF7FF;
    if (__builtin_expect(param_get(loader_params(), em_name, &em), 0))
        m = em;
    u64 e = 0;
    if (__builtin_expect(param_get(loader_params(), ee_name, &ee), 0))
        e = ee;
    reg64(m_regs, base() + 0x4003A8) = -1;
    reg64(m_regs, base() + 0x4003A0) = m;
    reg64(m_regs, base() + 0x4003B0) = e;
}

void ciu_fir::init()
{
    u64 em = 0, ee = 0;
    u64 m = 0;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.ciu_em", &em), 0))
        m = em;
    u64 e = 0x3FE0000000000000UL;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.ciu_ee", &ee), 0))
        e = ee;
    reg64(m_regs, 0x500928) = -1;
    reg64(m_regs, 0x500918) = m;
    reg64(m_regs, 0x500930) = e;
}

void mic_fir::init()
{
    u64 f0 = 0, f1 = 0;
    u64 a = 0xFD7E00000000UL;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.mic_f0", &f0), 0))
        a = f0 & 0xFFFE00000000UL;
    u64 b = 0x28000000000UL;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.mic_f1", &f1), 0))
        b = f1 & 0xFFFEFFFE00000000UL;
    reg64(m_regs, 0x50A230) = a;
    reg64(m_regs, 0x50A238) = b;
}

void ioc_fir::init()
{
    u64 em = 0, ee = 0;
    u64 m = 0;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.ioc_em", &em), 0))
        m = em;
    u64 e;
    if (__builtin_expect(param_get(loader_params(), "be.0.fir.ioc_ee", &ee), 0))
        e = ee;
    else
        e = 0x070FB0FB03F03F0FUL;
    reg64(m_regs, 0x512010) = 0xFFFF00000000F000UL;
    reg64(m_regs, 0x513010) = 0xFFFF00000000F000UL;
    reg64(m_regs, 0x508518) = m;
    reg64(m_regs, 0x508510) = e;
}

void spu_fir::dump()
{
    console_puts("*** dump spu");
    g_console.set_base(10);
    put_long(m_index);
    console_puts(" fir regs ***\n");
    print_reg("spu_fir(0x", base() + 0x400380, reg64(m_regs, base() + 0x400380));
    print_reg("spu_fir_error_mask(0x", base() + 0x400398, reg64(m_regs, base() + 0x400398));
    print_reg("spu_fir_checkstop_enable(0x", base() + 0x4003B0, reg64(m_regs, base() + 0x4003B0));
}

void spu_fir::detect()
{
    u64 fir = reg64(m_regs, base() + 0x400380);
    if (__builtin_expect(fir != 0, 0)) {
        console_puts("*** [DETECT] unit: spu");
        g_console.set_base(10);
        put_long(m_index);
        console_puts(" ***\n");
        print_reg("spu_fir(0x", base() + 0x400380, fir);
    }
}

void ras_global_fir::detect()
{
    u32 checkstop = reg32(m_regs, 0x509C00);
    u32 recoverable = reg32(m_regs, 0x509C08);
    if (__builtin_expect(checkstop != 0, 0)) {
        console_puts("*** [DETECT HW Error] unit: global fir, cause: checkstop ***\n");
        print_reg("ras_checkstop_fir(0x", 0x509C00, checkstop);
    }
    if (__builtin_expect(recoverable != 0, 0)) {
        console_puts("*** [DETECT HW Error] unit: global fir, cause: recoverable ***\n");
        print_reg("ras_recoverable_fir(0x", 0x509C08, recoverable);
        print_reg("ras_fir_enable_mask(0x", 0x509C20, reg32(m_regs, 0x509C20));
    }
}

void ras_global_fir::dump()
{
    console_puts("*** dump global fir regs ***\n");
    print_reg("ras_checkstop_fir(0x", 0x509C00, reg32(m_regs, 0x509C00));
    print_reg("ras_recoverable_fir(0x", 0x509C08, reg32(m_regs, 0x509C08));
    print_reg("ras_fir_enable_mask(0x", 0x509C20, reg32(m_regs, 0x509C20));
    print_reg("ras_lerr_counter_stat(0x", 0x509C28, reg32(m_regs, 0x509C28));
}

void biu_fir::dump()
{
    console_puts("*** dump biu fir regs ***\n");
    print_reg("biu_fir(0x", 0x500B00, reg64(m_regs, 0x500B00));
    print_reg("biu_fir_error_mask(0x", 0x500B08, reg64(m_regs, 0x500B08));
    print_reg("biu_fir_checkstop_enable(0x", 0x500B30, reg64(m_regs, 0x500B30));
}

void biu_fir::detect()
{
    u64 fir = reg64(m_regs, 0x500B00);
    if (__builtin_expect(fir != 0, 0)) {
        console_puts("*** [DETECT] unit: biu ***\n");
        print_reg("biu_fir(0x", 0x500B00, fir);
    }
}

void l2_fir::dump()
{
    console_puts("*** dump l2 fir regs ***\n");
    print_reg("l2_fir(0x", 0x500800, reg64(m_regs, 0x500800));
    print_reg("l2_fir_error_mask(0x", 0x500808, reg64(m_regs, 0x500808));
    print_reg("l2_fir_checkstop_enable(0x", 0x500830, reg64(m_regs, 0x500830));
    print_reg("l2_mode_setup1(0x", 0x500848, reg64(m_regs, 0x500848));
}

void l2_fir::detect()
{
    u64 fir = reg64(m_regs, 0x500800);
    if (__builtin_expect(fir != 0, 0)) {
        console_puts("*** [DETECT] unit: l2 ***\n");
        print_reg("l2_fir(0x", 0x500800, fir);
    }
}

void ioc_fir::dump()
{
    console_puts("*** dump ioc fir regs ***\n");
    print_reg("ioc_fir(0x", 0x508528, reg64(m_regs, 0x508528));
    print_reg("ioc_fir_error_mask(0x", 0x508518, reg64(m_regs, 0x508518));
    print_reg("ioc_fir_checkstop_enable(0x", 0x508510, reg64(m_regs, 0x508510));
    print_reg("bic_if0thr(0x", 0x512010, reg64(m_regs, 0x512010));
    print_reg("bic_if1thr(0x", 0x513010, reg64(m_regs, 0x513010));
    print_reg("bic_if0ccnt(0x", 0x512020, reg64(m_regs, 0x512020));
    print_reg("bic_if1ccnt(0x", 0x513020, reg64(m_regs, 0x512020));
}

void ioc_fir::detect()
{
    u64 fir = reg64(m_regs, 0x508528);
    if (__builtin_expect(fir != 0, 0)) {
        console_puts("*** [DETECT] unit: ioc ***\n");
        print_reg("ioc_fir(0x", 0x508528, fir);
        print_reg("bic_if0rcnt(0x", 0x512018, reg64(m_regs, 0x512018));
        print_reg("bic_if1rcnt(0x", 0x513018, reg64(m_regs, 0x513018));
        print_reg("bic_if0ccnt(0x", 0x512020, reg64(m_regs, 0x512020));
        print_reg("bic_if1ccnt(0x", 0x513020, reg64(m_regs, 0x513020));
    }
}

void mic_fir::dump()
{
    console_puts("*** dump mic fir regs ***\n");
    print_reg("mic_fir0(0x", 0x50A230, reg64(m_regs, 0x50A230));
    print_reg("mic_fir1(0x", 0x50A238, reg64(m_regs, 0x50A238));
}

void mic_fir::detect()
{
    u64 fir0 = reg64(m_regs, 0x50A230);
    u64 fir1 = reg64(m_regs, 0x50A238);
    if (__builtin_expect((fir0 & 0xFFFE000000000000UL) != 0, 0)) {
        console_puts("*** [DETECT] unit: mic ***\n");
        print_reg("mic_fir0(0x", 0x50A230, fir0);
        print_reg("mic_fir1(0x", 0x50A238, fir1);
    }
}

void ciu_fir::dump()
{
    console_puts("*** dump ciu fir regs ***\n");
    print_reg("ciu_fir(0x", 0x500900, reg64(m_regs, 0x500900));
    print_reg("ciu_fir_error_mask(0x", 0x500908, reg64(m_regs, 0x500908));
    print_reg("ciu_fir_checkstop_enable(0x", 0x500930, reg64(m_regs, 0x500930));
}

void ciu_fir::detect()
{
    u64 fir = reg64(m_regs, 0x500900);
    if (__builtin_expect(fir != 0, 0)) {
        console_puts("*** [DETECT] unit: ciu ***\n");
        print_reg("ciu_fir(0x", 0x500900, fir);
    }
}

class be_ras {
public:
    int m_node;
    u64 m_regs;
    fir_unit *m_units[14];
    ras_global_fir m_global;
    l2_fir m_l2;
    biu_fir m_biu;
    ciu_fir m_ciu;
    mic_fir m_mic;
    ioc_fir m_ioc;
    spu_fir m_spu0, m_spu1, m_spu2, m_spu3, m_spu4, m_spu5, m_spu6, m_spu7;

    be_ras(unsigned int node);
};

be_ras::be_ras(unsigned int node)
    : m_node(node), m_regs(sub_2BF324(node)->regs), m_units(),
      m_global(node), m_l2(node), m_biu(node), m_ciu(node), m_mic(node), m_ioc(node),
      m_spu0(node, 0), m_spu1(node, 1), m_spu2(node, 2), m_spu3(node, 3),
      m_spu4(node, 4), m_spu5(node, 5), m_spu6(node, 6), m_spu7(node, 7)
{
    memset_stub(m_units, 0, sizeof m_units);
    m_units[13] = &m_global;
    m_units[0] = &m_l2;
    u32 enabled = reg32(m_regs, 0x509C38);
    m_units[1] = &m_biu;
    m_units[2] = &m_ciu;
    m_units[3] = &m_mic;
    m_units[4] = &m_ioc;
    m_units[5] = &m_spu0;
    m_units[6] = &m_spu1;
    m_units[7] = &m_spu2;
    m_units[8] = &m_spu3;
    m_units[9] = &m_spu4;
    m_units[10] = &m_spu5;
    m_units[11] = &m_spu6;
    m_units[12] = &m_spu7;
    for (unsigned int i = 0; i < 8; i++)
        if (__builtin_expect((enabled >> i & 1) == 0, 0))
            m_units[12 - i] = 0;
}

class be_ras_manager {
public:
    unsigned int m_count;
    be_ras **m_nodes;

    be_ras_manager();
    void detect();
    void init_all()
    {
        if (__builtin_expect(platform_mode_zero(loader_params()), 0))
            return;
        for (unsigned int i = 0; i < m_count; i++) {
            be_ras *r = m_nodes[i];
            if (__builtin_expect(r != 0, 1))
                for (int j = 0; j != 14; j++)
                    if (__builtin_expect(r->m_units[j] != 0, 1))
                        r->m_units[j]->init();
        }
    }
    void detect_inline()
    {
        if (__builtin_expect(platform_mode_zero(loader_params()), 0))
            return;
        for (unsigned int i = 0; i < m_count; i++) {
            be_ras *r = m_nodes[i];
            if (__builtin_expect(r != 0, 1))
                for (int j = 0; j != 14; j++)
                    if (__builtin_expect(r->m_units[j] != 0, 1))
                        r->m_units[j]->detect();
        }
    }
};

be_ras_manager *g_be_ras;

be_ras_manager::be_ras_manager()
{
    u64 n = sub_2BF2EC();
    m_nodes = 0;
    m_count = n;
    m_nodes = (be_ras **)std::malloc(8 * n);
    memset_stub(m_nodes, 0, 8 * n);
    if (__builtin_expect(platform_mode_zero(loader_params()), 0))
        return;
    for (unsigned int i = 0; i < m_count; i++) {
        if (__builtin_expect(sub_2BF324(i) != 0, 1))
            m_nodes[i] = new (std::nothrow) be_ras(i);
    }
}

void be_ras_manager::detect()
{
    detect_inline();
}

void be_ras_init()
{
    g_be_ras = new (std::nothrow) be_ras_manager;
    g_be_ras->detect_inline();
    u64 on = 0;
    param_get(loader_params(), "sys.lv1.be_ras", &on);
    if (__builtin_expect(on != 0, 0))
        g_be_ras->init_all();
}
