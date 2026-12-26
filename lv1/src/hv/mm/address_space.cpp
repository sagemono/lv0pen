#define RW_SPIN_LOCK_PLAIN_INIT
#include "heap.h"
#include "ref.h"
#include "section.h"
#include "console.h"
#include "loader_param.h"
#include "cellos_std.h"
#include "address_space.h"
#include "logger.h"
#include "unit_static.h"
#include "unit_counter.h"
#include "addr_pair.h"

static address_space_unit s_address_space_unit;

unsigned int last_cpu();

static release_epoch **s_cpu_release_epochs;

release_epoch *cpu_release_epoch(unsigned int cpu)
{
    return s_cpu_release_epochs[cpu];
}

void init_cpu_release_epochs()
{
    unsigned int last = last_cpu();
    s_cpu_release_epochs = (release_epoch **)cpu_allocate((last + 1) * sizeof(release_epoch *), 0);
    if (__builtin_expect(s_cpu_release_epochs == 0, 0))
        abend_memory_shortage();
    for (unsigned int i = 0; i <= last; i++) {
        s_cpu_release_epochs[i] = new (allocate_from(cpu_heap(i), cpu_page_pool(i),
                                                     cpu_release_pool(i), sizeof(release_epoch), 0))
            release_epoch;
        if (__builtin_expect(s_cpu_release_epochs[i] == 0, 0))
            abend_memory_shortage();
    }
}

address_space_base::~address_space_base()
{
    if (__builtin_expect(m_data != 0, 0))
        std::free(m_data);
}

char *g_be_regs;

static inline void eieio() { __asm__ volatile("eieio" ::: "memory"); }
static inline void sync() { __asm__ volatile("sync" ::: "memory"); }
static inline void isync() { __asm__ volatile("isync" ::: "memory"); }

static inline volatile u64 *be_reg(u64 off)
{
    return (volatile u64 *)(g_be_regs + off);
}

static inline void be_write(u64 off, u64 v)
{
    *be_reg(off) = v;
    eieio();
    (void)*be_reg(off);
    sync();
}

static inline void be_param(const char *name, u64 off)
{
    u64 v = 0;
    if (loader_param_get(loader_params(), name, &v))
        be_write(off, v);
}

#define REAL(a) ((a) | 0x8000000000000000UL)

void iic_register(iic *c, int source, void (*fn)(), u64 arg);

iic *g_iics[2];

void tkm_interrupt()
{
    *be_reg(0x50AFE8) = *be_reg(0x50AFE8);
}

void be_ram_init()
{
    iic_register(g_iics[cpu_id()], 18, (void (*)())tkm_interrupt, 0);
    u64 base = bp_base(loader_params());
    if (swap_pointer(&g_be_regs, (char *)base) != 0)
        return;
    sync();
    *be_reg(0x50A040) &= ~0x4000000000000000UL;
    sync();
    isync();
    u64 enable = 0;
    loader_param_get(loader_params(), "lv1.ram.enable", &enable);
    if (enable == 0)
        return;
    u64 ppe_ragid = 0, spe_ragid = 0;
    loader_param_get(loader_params(), "lv1.ram.ppe_ragid", &ppe_ragid);
    loader_param_get(loader_params(), "lv1.ram.spe_ragid", &spe_ragid);
    be_param("lv1.ram.mic_tm_threshold_0", 0x50A0A8);
    be_param("lv1.ram.mic_tm_threshold_1", 0x50A1E8);
    be_param("lv1.ram.ioc_ioif0_quethshld", 0x511C60);
    be_param("lv1.ram.ioc_ioif1_quethshld", 0x511C68);
    *be_reg(0x50AFE8) = 31;
    be_param("lv1.ram.tkm_mbar", 0x50AFC8);
    be_param("lv1.ram.tkm_ioif0_ar", 0x50AFD0);
    be_param("lv1.ram.tkm_ioif1_ar", 0x50AFD8);
    be_param("lv1.ram.tkm_pr", 0x50AFE0);
    be_param("lv1.ram.tkm_cr", 0x50AFC0);
    be_param("lv1.ram.biu_modesetup1", 0x500B48);
    be_param("lv1.ram.biu_modesetup2", 0x500B50);
    (void)*be_reg(0x500B50);
    sync();
    *be_reg(0x511C00) |= 0x400000000000UL;
    sync();
    u64 faultbm = 0;
    loader_param_get(loader_params(), "be.0.spu.faultbm", &faultbm);
    for (int i = 0; i < 8; i++) {
        if ((faultbm >> (7 - i)) & 1)
            continue;
        u64 off = 0x400280 + i * 0x2000;
        *be_reg(off) = spe_ragid;
        (void)*be_reg(off);
        sync();
        *be_reg(off + 8) = 1;
        (void)*be_reg(off + 8);
        sync();
    }
}

struct iic_unit { u64 pad[2]; u32 unit; };
struct iic_node { u64 pad0; iic_unit *unit; };
struct iic_target {
    iic_node *node;
    u64 pad8;
    u32 cls;
};
struct iic_route {
    iic_target *target;
    u64 regs;
};

void iic_route_init(iic_route *r)
{
    iic_target *t = r->target;
    u64 unit = t->node->unit->unit;
    u32 cls = t->cls;
    volatile u64 *ctl = (volatile u64 *)0x20000511C00UL;
    *ctl |= 0x10000800;
    *(volatile u64 *)REAL(r->regs + 0x440) = cls | (unit << 4);
}

void iic::set_priority(u64 prio)
{
    *(volatile u64 *)REAL(m_regs + 0x410 + m_thread) = prio << 4;
}

void spurious_interrupt(int unit, u64 status)
{
    console_puts("spurious interrupt: pu_thread #");
    put_long(cpu_id());
    console_puts(" unit:");
    put_long(unit);
    console_puts(" interrupt: ");
    g_console.set_base(16);
    put_long(status);
    g_console.set_base(10);
    console_puts("\n");
    if (unit == 16) {
        volatile long *ioc = (volatile long *)0x20000510920UL;
        long e = *ioc;
        if (e < 0) {
            console_puts("I/O exception: ");
            g_console.set_base(16);
            put_long(e);
            g_console.set_base(10);
            console_puts("\n");
            *ioc = 0;
        }
    }
}

void iic::dispatch(section_record *rec)
{
    section_list *epoch = 0;
    bool entered = false;
    for (;;) {
        u64 v = *(volatile u64 *)REAL(m_regs + 0x408 + m_thread);
        if (!(v & 0x80000000))
            break;
        if (v & 0x40000000)
            continue;
        if (!entered) {
            epoch = (section_list *)cpu_release_epoch(cpu_id());
            section_list *l = (section_list *)cpu_release_epoch(cpu_id());
            u64 tb = section_time_base();
            section_record *first = l->first;
            entered = true;
            l->first = rec;
            rec->time = tb;
            rec->next = first;
            if (first == 0)
                l->oldest = tb;
        }
        unsigned int cls = (v >> 8) & 0xF;
        if (cls == 14) {
            u64 s = *(volatile u64 *)REAL(m_regs + 0x448);
            if (s & 4)
                call(16, v);
            if (s & 2)
                call(17, v);
            if (s & 1)
                call(18, v);
            *(volatile u64 *)REAL(m_regs + 0x448) = s;
        } else {
            call(cls, v);
        }
    }
    if (entered) {
        section_record *prev = (section_record *)epoch;
        section_record *p;
        while ((p = prev->next) != rec)
            prev = p;
        section_record *next = rec->next;
        prev->next = next;
        if (next == 0)
            epoch->oldest = prev->time;
    }
    *(volatile u64 *)REAL(m_regs + 0x418 + m_thread) = 0xF8;
}

iic *cpu_iic(unsigned int cpu)
{
    return g_iics[cpu];
}

u32 g_free_lpids;

address_space *g_lv1_address_space;

address_space *lv1_address_space()
{
    return g_lv1_address_space;
}

address_space::~address_space()
{
    if (this == g_lv1_address_space)
        return;
    address_space_base *base = this;
    void *data = base->m_data;
    if (data != 0) {
        as_hook const *h, *end;
        ADDR_PAIR(h, end, g_as_dtors, g_as_dtors_end);
        for (; h != end; h++)
            (*h)(this);
        base->m_data = 0;
        std::free(data);
    }
    if (__builtin_expect(m_lpid != 0, 1)) {
        u32 bit = 1U << (31 - m_lpid);
        u32 old, v;
        __asm__ volatile("1: lwarx %0,0,%2\n\tor %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(v) : "r"(&g_free_lpids), "r"(bit) : "cr0", "memory");
    }
    if (__builtin_expect(m_htab != 0, 1))
        free_pages(m_pool, (u64)m_htab, m_htab_order);
}

static inline u32 take_lpid()
{
    u32 w, old, low;
    do {
        w = g_free_lpids;
        if (__builtin_expect(w == 0, 0))
            return 0;
        low = w & -w;
        u32 v;
        __asm__ volatile("1: lwarx %0,0,%2\n\tand %1,%0,%3\n\tstwcx. %1,0,%2\n\tbne- 1b"
                         : "=&r"(old), "=&r"(v) : "r"(&g_free_lpids), "r"(~low) : "cr0", "memory");
    } while (old != w);
    return __builtin_clz(low);
}

address_space::address_space(u64 *status, int order, int lp_count, u64 lp_sizes)
{
    m_lp_sizes = lp_sizes;
    m_htab = 0;
    m_pool = t_page_pool;
    u32 id = take_lpid();
    m_lp_count = lp_count;
    m_lpid = id;
    m_htab_order = order;
    if (__builtin_expect(*status != 0, 0))
        return;
    if (__builtin_expect(id == 0, 0)) {
        *status = 0x682FBD3DAF45DE00UL;
        return;
    }
    m_htab = allocate_pages(t_page_pool, order);
    if (__builtin_expect(m_htab != 0, 1)) {
        as_init_hook const *h, *end;
        char *start, *data_end;
        ADDR_QUAD(h, end, start, data_end, g_as_ctors, g_as_ctors_end,
                  g_segment_block_start, g_segment_block_end);
        void *data = std::malloc(data_end - start);
        if (__builtin_expect(data != 0, 1)) {
            m_data = data;
            for (; h != end; h++)
                (*h)(status, this);
            return;
        }
    }
    *status = 1;
}

void create_lv1_address_space()
{
    void *p = cpu_allocate(112, 0);
    address_space *t = (address_space *)p;
    if (p != 0)
        new (p) address_space(cpu_release_pool(cpu_id()));
    g_lv1_address_space = t;
    t->add_ref();
}
