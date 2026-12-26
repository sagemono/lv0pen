#define PPE_CONTEXT_UNIT
#define SPIN_LOCK_LATE_LOCK
#define SPIN_LOCK_PTR_REF
#define PPE_CONTEXT_OF_TLS
#include "ppe_context.h"
#include "cpu.h"
#include "cellos_std.h"
#include "unit_counter.h"
#include "addr_pair.h"

extern u64 g_ppe_context_count_a;
extern u64 g_ppe_context_count_b;
extern u64 g_ppe_context_count_c;
extern u64 g_ppe_context_count_d;
struct ppe_context_unit_a { ppe_context_unit_a() { g_ppe_context_count_a++; } };
struct ppe_context_unit_b { ppe_context_unit_b() { g_ppe_context_count_b++; } };
struct ppe_context_unit_c { ppe_context_unit_c() { g_ppe_context_count_c++; } };
struct ppe_context_unit_d { ppe_context_unit_d() { g_ppe_context_count_d++; } };
static ppe_context_unit_a s_unit_a;
static ppe_context_unit_b s_unit_b;
static ppe_context_unit_c s_unit_c;
static second_unit s_second_unit;
static ppe_context_unit_d s_unit_d;

class zeroed_lock : public spin_lock::lock {
public:
    zeroed_lock(spin_lock *l)
    {
        m_lock = l;
        m_msr = 0;
        m_held = true;
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        __asm__("" : : "m"(*this));
        m_msr = msr;
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
};

static inline void call_timer(void (*fn)(u64), u64 arg)
{
    __asm__ volatile("mr 3,%1\n\tstdu %2,-112(1)\n\tbctrl\n\taddi 1,1,112"
                     : : "c"(fn), "r"(arg), "r"(0UL)
                     : "r0", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12",
                       "lr", "cr0", "cr1", "cr5", "cr6", "cr7", "memory");
}

extern char g_tls_timers[], g_tls_start[];

static inline void *partition_timers(partition_ppe *p)
{
    u64 var, start;
    ADDR_PAIR(var, start, g_tls_timers, g_tls_start);
    return (void *)(var + *(u64 *)((char *)p + 40) - start);
}

void context_entry(void (*fn)(u64), u64 arg, heap *h, stockpile *pool, auto_release_object **release);
void context_timer(ppe_context *ctx);

static inline void mtspr_lpidr(u64 v) { __asm__ volatile("mtspr 319,%0" : : "r"(v)); }
static inline void mtspr_sdr1(u64 v) { __asm__ volatile("mtspr 25,%0" : : "r"(v)); }
static inline void mtspr_hdec(u64 v) { __asm__ volatile("mtspr 310,%0" : : "r"(v)); }
static inline void mtspr_dec(u64 v) { __asm__ volatile("mtdec %0" : : "r"(v)); }
static inline void mtspr_tscr(u64 v) { __asm__ volatile("mtspr 921,%0" : : "r"(v)); }
static inline u64 mfspr_tscr() { u64 v; __asm__ volatile("mfspr %0,921" : "=r"(v)); return v; }
static inline u64 mfspr_ctrl() { u64 v; __asm__ volatile("mfspr %0,136" : "=r"(v)); return v; }
template <class T> static inline T *swap_if_null(T **p, T *v)
{
    T *old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%3\n\tbne- 2f\n\tstdcx. %2,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(v), "r"((T *)0) : "cr0", "memory");
    return old;
}

class msr_section {
public:
    u64 m_msr;

    msr_section()
    {
        __asm__ volatile("mfmsr %0" : "=r"(m_msr));
        __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(0UL) : "memory");
    }
    ~msr_section()
    {
        __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop"
                         : : "r"(m_msr & 0xffff) : "memory");
    }
};

static inline u64 mftb()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}

void ppe_context::set_enabled(u64 a, u64 b, u64 c, u64 d)
{
    m_enabled[0] = a;
    m_enabled[1] = b;
    m_enabled[2] = c;
    m_enabled[3] = d;
}

void ppe_context::clear_flag_1832()
{
    m_flags[8] = 0;
}

void ppe_context::set_flag_1833()
{
    m_flags[9] = 1;
}

bool ppe_context::flag_1833()
{
    return m_flags[9];
}

u64 ppe_context::get_register(int n)
{
    if (n < 32)
        return m_gpr[n];
    if (n < 64)
        return m_fpr[n - 32];
    if (n < 128)
        return m_vr[n - 64];
    if (n < 132)
        return m_r1592[n - 127];
    switch (n) {
    case 132: return m_srr0;
    case 133: return m_srr1;
    case 134: return m_ctr;
    case 135: return m_xer;
    case 136: return m_lr;
    case 137: return m_cr;
    case 138: return m_fpscr;
    case 139: return m_vrsave;
    case 140: return m_vscr;
    case 141: return m_dsisr;
    case 142: return m_dar;
    case 143: return m_srr0_reg;
    case 144: return m_srr1_reg;
    case 145: return m_spr[0];
    case 146: return m_spr[1];
    case 147: return m_spr[2];
    case 148: return m_spr[3];
    case 149: return m_spr[4];
    case 150: return m_spr[5];
    case 151: return m_spr[6];
    case 152: return m_spr[7];
    case 153: return m_spr[8];
    case 154: return m_spr[9];
    case 155: return m_spr[10];
    case 156: return m_spr[11];
    case 157: return m_spr[12];
    case 158: return m_spr[13];
    }
    return ((u64 *)this)[n - 149];
}

void ppe_context::set_dabr(u64 dabr, u64 dabrx)
{
    __asm__ volatile("mtspr 1013,%0" : : "r"(dabr));
    __asm__ volatile("mtspr 1015,%0" : : "r"(dabrx));
    m_spr[0] = dabr;
    m_spr[1] = dabrx;
}

bool ppe_context::take_pending(int bit)
{
    int word = bit / 64;
    u64 mask = 1UL << (63 - bit % 64);
    u64 old = m_pending[word];
    u64 v = old & ~mask;
    m_pending[word] = v;
    m_pending_out[word] = v;
    return (mask & old) != 0;
}

static inline u64 hid6_for(address_space *as, u64 hid6)
{
    u64 b = 0, a = 0;
    u64 sizes = as->m_lp_sizes;
    if (as->m_lp_count > 0)
        a = (u64)(2 - (((int)(sizes >> 56) - 16) >> 2)) << 46;
    if (as->m_lp_count > 1)
        b = (u64)(2 - (((int)((sizes >> 48) & 0xFF) - 16) >> 2)) << 44;
    return (hid6 & ~0xF00000000000UL) | a | b;
}

static inline void load_address_space(address_space *as)
{
    rw_spin_lock::reader_lock lock(&as->m_rw_lock);
    mtspr_lpidr(as->m_lpid);
    mtspr_sdr1((u64)as->m_htab | (as->m_htab_order - 18));
}

void lpar_ppe::switch_address_space()
{
    u64 ctx = (u64)&t_context_data;
    u64 cur = *(volatile u64 *)&m_current;
    if (__builtin_expect(m_space == (address_space *)cur, 0)) {
        ((volatile lpar_ppe *)this)->m_current->release();
        m_current = 0;
        __asm__ volatile("lwsync" ::: "memory");
        ((ppe_context_data *)ctx)->m_flags[11] = 0;
        return;
    }
    {
        __asm__ volatile("ptesync" ::: "memory");
        address_space *old = (address_space *)*(volatile u64 *)&m_current;
        msr_section off;
        {
            rw_spin_lock::reader_lock lock(&old->m_rw_lock);
            mtspr_lpidr(0);
        }
        address_space *as = m_space;
        m_hid6 = hid6_for(as, modify_hid6(0, 0));
        {
            rw_spin_lock::reader_lock lock(&as->m_rw_lock);
            mtspr_lpidr(as->m_lpid);
            mtspr_sdr1((u64)as->m_htab | (as->m_htab_order - 18));
            modify_hid6(m_hid6, -1);
        }
        m_current->release();
        m_current = 0;
        __asm__ volatile("lwsync" ::: "memory");
        ((ppe_context_data *)ctx)->m_flags[11] = 0;
    }
}

inline __attribute__((used)) void hv_timers::set_hdec()
{
    long d = m_timers[0].deadline;
    long t1 = m_timers[1].deadline;
    if (__builtin_expect(t1 < d, 1))
        d = t1;
    long t2 = m_timers[2].deadline;
    if (__builtin_expect(d > t2, 1))
        d = t2;
    long left, max = 0x7FFFFFFF;
    left = d - mftb();
    mtspr_hdec(std::min(max, left));
    if (__builtin_clz(mfspr_ctrl()) != 0) {
        __asm__ volatile("isync");
        cpu_iic(cpu_id() - __builtin_clz(mfspr_ctrl()))->set_priority(0);
    }
}

lpar_ppe::lpar_ppe(u64 *status, partition_ppe *partition, u64 rmor)
{
    int n = sub_2BF2FC();
    m_barrier.m_state = n;
    m_ctrl = 0;
    m_barrier.m_count = n;
    m_list.m_head = 0;
    m_tp[0] = 0;
    m_tp[1] = 0;
    m_current = 0;
    address_space *as = lv1_address_space();
    m_rmor = rmor;
    m_r80 = *(u64 *)((char *)partition + 24) + 784;
    m_hid6 = 0x0001001400000000UL;
    m_hid1 = 0x9C30104000000000UL;
    m_space = as;
    m_partition = partition;
    m_r88 = 0;
    m_r96 = 0;
    m_tscr = mfspr_tscr();
    m_r128 = 0;
    m_shared_data = 0;
    m_start_status = 0;
    as->add_ref();
    m_tp[0] = 0;
    m_tp[1] = 0;
}

void ppe_context::get_pending(u64 *out)
{
    u64 (&p)[4] = m_pending;
    out[0] = p[0];
    out[1] = p[1];
    out[2] = p[2];
    out[3] = p[3];
}

ppe_context::ppe_context(u64 *status, lpar_ppe *owner, unsigned int cpu, u64 lpcr, u64 entry,
                         u64 arg, heap *h, stockpile *pool, auto_release_object **release)
{
    m_r0_init = 0x18000000000000UL;
    m_ctr = 0;
    m_srr0 = 0;
    m_srr1 = 0;
    m_xer = 0;
    m_lr = 0;
    m_cr = 0;
    m_dsisr = 0;
    m_dar = 0;
    m_srr0_reg = 0;
    m_srr1_reg = 0;
    m_deadline_c = 0;
    for (int i = 0; i < 5; i++)
        m_r88[i] = 0;
    memset_stub(m_gpr, 0, sizeof m_gpr);
    m_r496 = 1280;
    m_lpcr = lpcr;
    for (int i = 0; i < 14; i++)
        m_spr[i] = 0;
    memset_stub(m_fpr, 0, sizeof m_fpr);
    memset_stub(m_vr, 0, sizeof m_vr);
    m_vrsave = 0;
    m_vscr = 0;
    m_vector_entry = (u64)sub_2660;
    for (int i = 0; i < 16; i++)
        m_r1280[i] = 0;
    m_fpscr = 0;
    for (int i = 0; i < 3; i++)
        m_scratch[i] = 0;
    m_interrupt_stack = get_cpu_info(owner->m_partition->m_cpus[cpu]->id)->interrupt_stack
                        + interrupt_stack_size();
    m_stack = 0;
    m_owner = owner;
    m_timers = (hv_timers *)lv1_scheduler(owner->m_partition->m_cpus[cpu]->id);
    m_cpu_info = get_cpu_info(owner->m_partition->m_cpus[cpu]->id);
    m_stats = m_r1544;
    m_run_time = 0;
    m_run_start = 0;
    for (int i = 0; i < 4; i++)
        m_r1544[i] = 0;
    m_pcpu = owner->m_partition->m_cpus[cpu];
    m_iic = cpu_iic(owner->m_partition->m_cpus[cpu]->id);
    for (int i = 0; i < 8; i++)
        m_r1592[i] = 0;
    sw_timer_init(m_timer, 0, (void (*)())context_timer, this);
    m_enabled = m_enabled_buf;
    m_cpu_mask = 1 << (7 - cpu);
    m_list_b = 0;
    m_cpu = cpu;
    m_r1838 = 0;
    for (int i = 0; i < 4; i++)
        m_pending[i] = 0;
    m_pending_out = m_pending_buf;
    for (int i = 0; i < 4; i++) {
        m_pending_buf[i] = 0;
        m_enabled_buf[i] = 0;
    }
    m_list_a = 0;
    for (int i = 0; i < 12; i++)
        m_flags[i] = 0;
    owner->m_tp[cpu] = (u64)this + 0x6F80;
    char *stack = (char *)allocate_from(h, pool, release, hv_stack_size(), 16);
    if (stack != 0) {
        memset_stub(stack, 0, hv_stack_size());
        m_stack = (u64)stack + hv_stack_size();
    } else if (*status == 0) {
        *status = 1;
    }
    const u64 *desc = (const u64 *)(void *)context_entry;
    for (int i = 0; i < 4; i++) {
        m_pending[i] = 0;
        m_pending_buf[i] = 0;
        m_enabled_buf[i] = 0;
    }
    m_enabled_buf[3] = 0;
    m_srr1 = 0x9000000000000000UL;
    m_srr0 = desc[0];
    m_gpr[1] = m_stack - 112;
    m_gpr[3] = entry;
    m_gpr[2] = desc[1];
    m_gpr[4] = arg;
    m_gpr[5] = (u64)h;
    m_gpr[6] = (u64)pool;
    m_gpr[7] = (u64)release;
    m_gpr[11] = desc[2];
    m_gpr[13] = (u64)this + 0x6F80;
}

void ppe_context::set_pending_buffer(u64 *buf)
{
    if (__builtin_expect(buf == 0, 1)) {
        m_pending_out = m_pending_buf;
        m_enabled = m_enabled_buf;
    } else {
        m_enabled = buf + 4;
        m_pending_out = buf;
    }
    u64 *out = m_pending_out;
    u64 (&p)[4] = m_pending;
    out[0] = p[0];
    out[1] = p[1];
    out[2] = p[2];
    out[3] = p[3];
}

u64 ppe_context::run_time()
{
    msr_section off;
    return m_run_time + (mftb() - m_run_start);
}

void return_to_guest(u64 srr0, u64 srr1)
{
    __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(0UL) : "memory");
    section_list *l = t_sections;
    section_record *r = &t_section;
    section_record *prev = (section_record *)l;
    section_record *p;
    while (__builtin_expect((p = prev->next) != r, 0))
        prev = p;
    section_record *next = r->next;
    prev->next = next;
    if (__builtin_expect(next == 0, 1))
        l->oldest = prev->time;
    sub_10A4();
    ppe_context *ctx = current_context();
    if (ctx->m_flags[6] != 0) {
        mtspr_dec(0);
        ctx->m_flags[6] = 0;
    }
    __asm__ volatile("mtsrr0 %0\n\tmtsrr1 %1\n\trfid" : : "r"(srr0), "r"(srr1));
}

void ppe_slot_set(ppe_slot *s, lpar_ppe *p)
{
    s->m_next = p;
    s->m_lpar = p;
    for (unsigned int i = 0; i < (unsigned int)sub_2BF2FC(); i++)
        p->context(i)->m_r1592[5] = 0x7FFFFFFF;
}

void lpar_ppe::set_tscr(bool a, bool b, int c)
{
    u64 v = m_tscr & 0xFFFFFFFF07FE7FFFUL;
    if (a)
        v |= 0x8000;
    if (b)
        v |= 0x10000;
    v |= (long)c << 27;
    spin_lock::lock g(&m_partition->m_lock);
    m_tscr = v;
    mtspr_tscr(v);
}

void ppe_context::run_callbacks()
{
    section_list *l = t_sections;
    section_record *r = &t_section;
    u64 tb = section_time_base();
    section_record *first = l->first;
    l->first = r;
    r->time = tb;
    r->next = first;
    if (first == 0)
        l->oldest = tb;
    call_callbacks(&m_owner->m_list.m_head);
    section_record *pr = (section_record *)l;
    section_record *p;
    while ((p = pr->next) != r)
        pr = p;
    section_record *nx = r->next;
    pr->next = nx;
    if (nx == 0)
        l->oldest = pr->time;
}

void hw_thread_enter(hw_thread *t, hw_thread_save *save)
{
    u64 ctrl = (u32)mfspr_ctrl();
    save->m_run = ctrl & 1;
    {
        rw_spin_lock::reader_lock lock(&t->m_space->m_rw_lock);
        mtspr_lpidr(0);
    }
    ppe_context *ctx = current_context();
    lpar_ppe *p = ctx->m_owner;
    address_space *as = p->m_current;
    if (as == 0)
        as = p->m_space;
    t->m_space->release();
    t->m_space = as;
    as->add_ref();
    {
        rw_spin_lock::reader_lock lock(&as->m_rw_lock);
        mtspr_lpidr(as->m_lpid);
    }
    __asm__ volatile("mtspr 152,%0" : : "r"((u64)(p->m_ctrl | ((ctrl >> 8) & 0xFF0000))));
    __asm__ volatile("mtspr 318,%0" : : "r"(ctx->m_lpcr));
    __asm__ volatile("mtspr 312,%0" : : "r"(p->m_rmor));
    modify_hid6(p->m_hid6, -1);
    mtspr_sdr1((u64)as->m_htab | (as->m_htab_order - 18));
    modify_hid1(p->m_hid1, -1);
    mtspr_tscr(p->m_tscr);
    u64 owner = (u64)p;
    t->m_owner = owner | ctx->m_cpu_mask;
}

static inline void raise_if_pending(ppe_context *c)
{
    spin_lock::lock g(&c->m_owner->m_partition->m_lock);
    if (__builtin_expect(c->m_flags[6] != 0, 0)) {
        c->m_flags[6] = 0;
        mtspr_dec(0);
    }
    bool any = false;
    for (u64 i = 0; i < 4; i++)
        if (c->m_enabled[i] & c->m_pending[i]) {
            any = true;
            break;
        }
    if (__builtin_expect(any, 0))
        c->m_iic->set_priority(0);
}

void ppe_context::check_pending()
{
    ppe_context *c = this;
    c->m_flags[9] = 0;
    raise_if_pending(c);
}

void ppe_context::check_pending_if_idle()
{
    m_flags[8] = 1;
    if (__builtin_expect(m_flags[9] == 0, 1))
        raise_if_pending(this);
}

void lpar_ppe::set_hid6_high(u64 v)
{
    spin_lock::lock g(&m_partition->m_lock);
    m_hid6 = (m_hid6 & 0x1FFFFFFFFFFFFFUL) | (v & 0xFFE0000000000000UL);
}

void lpar_ppe::set_hid1_low(u64 v)
{
    spin_lock::lock g(&m_partition->m_lock);
    m_hid1 = (m_hid1 & 0xFFFFFFFE00000000UL) | (v & 0x1FFFFFFFFUL);
}

void lpar_ppe::set_hid1_bit(bool on)
{
    spin_lock::lock g(&m_partition->m_lock);
    u64 v;
    if (on)
        v = m_hid1 | 0x8000000000000UL;
    else
        v = m_hid1 & ~0x8000000000000UL;
    m_hid1 = v;
    if (current_context()->m_owner == this)
        modify_hid1(m_hid1, 0x8000000000000UL);
}

void ppe_slot_switch(ppe_slot *s, lpar_ppe *p)
{
    ppe_context *ctx = current_context();
    lpar_ppe *mine = ctx->m_owner;
    s->m_next = p;
    __asm__ volatile("sync" ::: "memory");
    unsigned int n = sub_2BF2FC();
    if (p->m_partition == mine->m_partition && ctx->m_vector_entry == (u64)sub_2660) {
        u64 line = 1UL << icache_line_shift();
        unsigned int me = ctx->m_cpu;
        for (unsigned int i = 0; i != n; i++) {
            ppe_context *c = p->context(i);
            if (me != i)
                c->m_iic->set_priority(0);
            for (u64 j = 0; j < 0x500; j += line)
                __asm__ volatile("dcbt 0,%0" : : "r"((char *)c + j));
        }
    } else {
        for (unsigned int i = 0; i != n; i++)
            p->context(i)->m_iic->set_priority(0);
    }
}

static inline ppe_context *context_of_volatile(u64 tp)
{
    ppe_context *c;
    __asm__ volatile("add %0,%1,t_context_data@tls" : "=r"(c) : "b"(tp));
    return c;
}

static inline unsigned char flag_of(u64 tp, int i)
{
    return *(volatile unsigned char *)&context_of_volatile(tp)->m_flags[i];
}

void lpar_ppe::enter_address_space(address_space *as)
{
    ppe_context *ctx = current_context();
    *(unsigned char *)&ctx->m_flags[11] = 2;
    while (__builtin_expect((u64)swap_if_null(&m_current, as) != 0, 0)) {
        __asm__ volatile("mr 1,1");
        while (__builtin_expect(((volatile lpar_ppe *)this)->m_current != 0, 0))
            ;
        __asm__ volatile("mr 2,2");
    }
    ((volatile lpar_ppe *)this)->m_current->add_ref();
    u64 cur = *(volatile u64 *)&m_current;
    if (m_space == (address_space *)cur)
        return;
    __asm__ volatile("sync" ::: "memory");
    unsigned int me = ctx->m_cpu;
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i != n; i++)
        if (__builtin_expect(me != i, 1))
            context_of_volatile(m_tp[i])->m_iic->set_priority(0);
    for (unsigned int i = 0; i != n; i++) {
        if (__builtin_expect(me == i, 0))
            continue;
        u64 tp = m_tp[i];
        if (__builtin_expect(flag_of(tp, 11) == 0, 0) && __builtin_expect(flag_of(tp, 3) == 0, 1)) {
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(flag_of(tp, 11) == 0, 0) && __builtin_expect(flag_of(tp, 3) == 0, 1))
                ;
            __asm__ volatile("mr 2,2");
        }
    }
    {
        rw_spin_lock::reader_lock lock(&m_space->m_rw_lock);
        mtspr_lpidr(0);
    }
    m_hid6 = hid6_for(as, modify_hid6(0, 0));
    {
        rw_spin_lock::reader_lock lock(&as->m_rw_lock);
        mtspr_lpidr(as->m_lpid);
    }
    mtspr_sdr1((u64)as->m_htab | (as->m_htab_order - 18));
    modify_hid6(m_hid6, -1);
}

void lpar_ppe::set_address_space(address_space *as)
{
    enter_address_space(as);
    m_space->release();
    m_space = as;
    as->add_ref();
    __asm__ volatile("li 0,0\n\t.long 0x7c200224" ::: "r0", "memory");
    switch_address_space();
}

typedef void (*context_hook)(ppe_context *);
extern context_hook const g_context_dtors[], g_context_dtors_end[];

void ppe_context::teardown()
{
    u64 stack = m_stack;
    if (__builtin_expect(stack != 0, 1))
        heap_free((void *)(stack - hv_stack_size()));
    timer_list_remove(partition_timers(m_owner->m_partition), m_timer);
    void *data = *(void **)&m_r1592[0];
    if (data != 0) {

        context_hook const *h, *end;
        ADDR_PAIR(h, end, g_context_dtors, g_context_dtors_end);
        for (; h != end; h++)
            (*h)(this);
        m_r1592[0] = 0;
        std::free(data);
    }
    ((lf_list *)&m_list_b)->clear();
    ((lf_list *)&m_list_a)->clear();
    sw_timer_fini(m_timer);
}

lpar_ppe::~lpar_ppe()
{
    void *p = m_shared_data;
    if (p != 0) {
        m_shared_data = 0;
        std::free(p);
    }
    m_space->release();
    unsigned int n = sub_2BF2FC();
    for (unsigned int i = 0; i != n; i++)
        if (m_tp[i] != 0)
            context(i)->teardown();
}

extern char g_tls_image[], g_tls_image_end[], g_tls_data_end[];

lpar_ppe *create_lpar_ppe(partition_ppe *partition, u64 rmor, u64 rm_size, u64 entry, u64 arg,
                          heap **heaps, stockpile **pools, auto_release_object ***releases)
{
    u64 line = 1UL << dcache_line_shift();
    u64 mask = -line;
    u64 head = (line + sizeof(lpar_ppe) - 1) & mask;
    u64 each = (line + (g_tls_image_end - g_tls_image) - 1) & mask;
    char *mem = (char *)allocate_from(*heaps, *pools, *releases, head + each * sub_2BF2FC(), 4096);
    u64 status = 0;
    if (mem == 0)
        return 0;
    lpar_ppe *p = new (mem) lpar_ppe(&status, partition, rmor);
    if (status != 0)
        return 0;
    char *blocks = mem + head;
    u64 lpcr = rmls_encoding(rm_size) | 6;
    u64 data = g_tls_data_end - g_tls_image;
    for (unsigned int i = 0; i < (unsigned int)sub_2BF2FC(); i++) {
        char *b = blocks + each * i;
        memcpy_stub(b, g_tls_image, data);
        memset_stub(b + data, 0, each - data);
        new (b + 0x7000 - 0x6F80) ppe_context(&status, p, i, i == 0 ? lpcr | 1 : lpcr, entry, arg,
                                             heaps[i], pools[i], releases[i]);
        if (status != 0) {
            delete p;
            return 0;
        }
    }
    return p;
}

static inline void section_enter(section_list *l, section_record *r)
{
    u64 tb = section_time_base();
    section_record *first = l->first;
    l->first = r;
    r->time = tb;
    r->next = first;
    if (__builtin_expect(first == 0, 1))
        l->oldest = tb;
}
static inline void section_leave(section_list *l, section_record *r)
{
    section_record *prev = (section_record *)l;
    section_record *p;
    while (__builtin_expect((p = prev->next) != r, 0))
        prev = p;
    section_record *next = r->next;
    prev->next = next;
    if (__builtin_expect(next == 0, 1))
        l->oldest = prev->time;

}

class thread_callback {
public:
    virtual ~thread_callback() { }
    virtual void invoke(ppe_context_data *ctx, bool running) = 0;
};
typedef callback_node<thread_callback> thread_callback_node;

static inline void call_thread_callbacks(u64 *head, ppe_context_data *ctx, bool running)
{
    u64 *prev = head;
    u64 cur = *prev;
    while (__builtin_expect(cur != 0, 1)) {
        thread_callback_node *n = (thread_callback_node *)(cur & ~1UL);
        u64 next = n->m_next;
        int marked = next & 1;
        if (__builtin_expect(marked != 0, 0)) {
            next &= ~1UL;
            if (__builtin_expect(lf_list::compare_and_swap(prev, cur, next) != cur, 0)) {
                prev = head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        n->callback()->invoke(ctx, running);
        cur = next;
    }
}

static inline void notify_waiters(ppe_context *c)
{
    if (__builtin_expect(c->m_flags[1] != 0, 0)) {
        spin_lock::holder g(&c->m_owner->m_partition->m_lock);
        c->m_flags[1] = 0;
        call_thread_callbacks(&c->m_list_b, c, false);
    }
}

static inline void kick(ppe_context *c)
{
    __asm__ volatile("sync" ::: "memory");
    c->m_iic->set_priority(0);
}

typedef void (*context_init_hook)(u64 *status, ppe_context *);
extern context_init_hook const g_context_ctors[], g_context_ctors_end[];
extern char g_context_data[], g_context_data_end[];
typedef void (*lpar_ppe_init_hook)(u64 *status, lpar_ppe *);
extern lpar_ppe_init_hook const g_lpar_ppe_ctors[], g_lpar_ppe_ctors_end[];
extern char g_lpar_ppe_data[], g_lpar_ppe_data_end[];

void context_entry(void (*fn)(u64), u64 arg, heap *h, stockpile *pool, auto_release_object **release)
{
    set_thread_allocator(h, pool, release);
    section_enter(t_sections, &t_section);
    section_msr(0xffff);
    ppe_context *ctx = current_context();
    u64 failed = 0;
    lpar_ppe *p = ctx->m_owner;
    if (ctx->m_cpu == 0) {
        pulse_hid1();
        lpar_ppe_init_hook const *k, *end;
        char *start, *data_end;
        ADDR_QUAD(k, end, start, data_end, g_lpar_ppe_ctors, g_lpar_ppe_ctors_end,
                  g_lpar_ppe_data, g_lpar_ppe_data_end);
        void *m = std::malloc(data_end - start);
        if (__builtin_expect(m != 0, 1)) {
            p->m_shared_data = m;
            while (k != end)
                (*k++)(&failed, p);
        } else
            failed = 1;
    }
    p->m_barrier.wait();
    context_init_hook const *k, *end;
    char *start, *data_end;
    ADDR_QUAD(k, end, start, data_end, g_context_ctors, g_context_ctors_end,
              g_context_data, g_context_data_end);
    void *data = std::malloc(data_end - start);
    if (__builtin_expect(data != 0, 1)) {
        ctx->m_r1592[0] = (u64)data;
        while (k != end)
            (*k++)(&failed, ctx);
    } else {
        failed = 1;
    }

    p->m_barrier.wait();
    lf_list::compare_and_swap((u64 *)&p->m_start_status, 0, failed);
    p->m_barrier.wait();
    fn(arg);
    ctx->m_flags[2] = 1;

    notify_waiters(ctx);
    kick(ctx);
    __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(0UL) : "memory");
    section_leave(t_sections, &t_section);
    sub_10A4();
}

void context_timer(ppe_context *ctx)
{
    partition_ppe *part = ctx->m_owner->m_partition;
    if (__builtin_expect(ctx->m_flags[1] != 0, 1)) {
        spin_lock::late_lock g(&part->m_lock);
        ctx->m_flags[6] = 1;
        ctx->m_flags[1] = 0;
        call_thread_callbacks(&ctx->m_list_b, ctx, false);
    }
    timer_list_remove(partition_timers(part), ctx->m_timer);
}

static inline void call_in_epoch(ppe_context *c, bool running)
{
    u64 *head = &c->m_list_a;
    if (__builtin_expect(*head != 0, 0)) {
        section_list *ep = (section_list *)cpu_release_epoch(cpu_id());
        section_record *r = (section_record *)&c->m_r1592[6];
        section_enter(ep, r);
        call_thread_callbacks(head, c, running);
        section_leave(ep, r);
    }
}

void ppe_context::resume()
{
    u64 *stats = m_stats;
    u64 tb = mftb();
    stats[2] = tb;
    stats[0]++;
    u64 line = 1UL << icache_line_shift();
    for (u64 i = 0; i < (u64)&((ppe_context *)0)->m_r1280; i += line)
        __asm__ volatile("dcbt 0,%0" : : "r"((char *)this + i));
    m_run_start = tb;
    m_flags[0] = 1;
    u64 run = m_run_time;
    u64 *wait = (u64 *)m_r1544[3];
    if (__builtin_expect(m_flags[7] != 0, 0))
        m_r1592[1] = tb - run;
    if (__builtin_expect(wait != 0, 0))
        *wait = tb - run;
    if (__builtin_expect(*(u32 *)(m_timer + 24) == 1, 0))
        timer_list_remove(partition_timers(m_owner->m_partition), m_timer);
    if (__builtin_expect(m_flags[6] != 0, 0)) {
        __asm__ volatile("mtdec %0" : : "r"(0x7FFFFFFF));
    } else {
        long zero = 0, max = 0x7FFFFFFF;
        long left = m_r1592[5] - tb;
        mtspr_dec(std::min(max, std::max(left, zero)));
    }
    call_in_epoch(this, true);
}

void ppe_context::suspend()
{
    call_in_epoch(this, false);
    u64 tb = mftb();
    if (__builtin_expect(m_flags[6] == 0, 1)) {
        long dec;
        __asm__ volatile("mfdec %0" : "=r"(dec));
        u64 deadline = tb + (int)dec;
        m_r1592[5] = deadline;
        if (__builtin_expect(m_flags[1] != 0, 0) && __builtin_expect(m_flags[5] != 0, 1)) {

            u64 *t = (u64 *)m_timer;
            *t = deadline;
            timer_list_add(partition_timers(m_owner->m_partition), (char *)t);
        }
    }
    u64 *stats = m_stats;
    m_run_time += tb - m_run_start;
    m_flags[0] = 0;
    stats[1] = mftb();
}

void periodic_tracer_poll(ppe_cpu *c);

void hv_external_interrupt()
{
    u64 tb = mftb();
    ppe_context *ctx = current_context();
    ppe_cpu *pcpu = ctx->m_pcpu;
    t_interrupt_time = tb;
    hv_timers *timers = ctx->m_timers;
    periodic_tracer_poll(pcpu);
    ctx->m_iic->dispatch((section_record *)&ctx->m_r1592[6]);
    int dec;
    __asm__ volatile("mfdec %0" : "=r"(dec));
    if (__builtin_expect(dec < 0, 0)) {
        ctx->m_flags[6] = 1;
        __asm__ volatile("mtdec %0" : : "r"(0x7FFFFFFF));
        if (__builtin_expect(ctx->m_flags[1] != 0, 0) && __builtin_expect(ctx->m_flags[5] != 0, 1)) {
            spin_lock::holder g(&ctx->m_owner->m_partition->m_lock);
            ctx->m_flags[1] = 0;
            call_thread_callbacks(&ctx->m_list_b, ctx, false);
        }
    }
    int hdec;
    __asm__ volatile("mfspr %0,310" : "=r"(hdec));
    if (__builtin_expect(hdec < 0, 0) && __builtin_expect((bool)(ctx->m_lpcr & 1), 0)) {
        long now = mftb();
        for (int i = 0; i < 3; i++) {
            hv_timer *t = &timers->m_timers[i];
            if (__builtin_expect((long)t->deadline <= now, 1))
                call_timer(t->fn, t->arg);
        }
        timers->set_hdec();
    }
}

bool ppe_context::raise(int bit)
{
    int word = bit / 64;
    u64 mask = 1UL << (63 - bit % 64);
    u64 old = m_pending[word];
    bool was = (mask & old) != 0;
    if (__builtin_expect(!was, 1)) {
        u64 v = old | mask;
        m_pending[word] = v;
        m_pending_out[word] = v;
        if (__builtin_expect(m_flags[1] != 0, 0) && __builtin_expect((mask & m_enabled[word]) != 0, 1)) {
            m_flags[1] = false;
            call_thread_callbacks(&m_list_b, this, false);
        }
        if (__builtin_expect(m_pcpu != current_context()->m_pcpu, 0))
            kick(this);
    }
    return was;
}

void ppe_context::wake()
{
    m_flags[2] = 1;
    notify_waiters(this);
    kick(this);
}

void ppe_context::check_wakeup()
{
    {
        spin_lock::lock g(&m_owner->m_partition->m_lock);
        if (__builtin_expect(m_flags[6] != 0, 0) && __builtin_expect(m_flags[5] != 0, 1))
            return;
        if (any_pending())
            return;
        unsigned char was = m_flags[1];
        m_flags[1] = 1;
        if (__builtin_expect(was != 1, 1))
            call_thread_callbacks(&m_list_b, this, true);
    }
    if (__builtin_expect(m_pcpu != current_context()->m_pcpu, 0))
        kick(this);
}

void enable_per_cpu_heaps();
void release_device_init_memory();
void logger_init();
void hv_log_init();
void run_boot_init_table();
void abend_memory_shortage() __attribute__((noreturn));

void ppe_context::poll_wakeup()
{
    if (__builtin_expect(m_flags[1] != 0, 0) && any_pending()) {
        m_flags[1] = 0;
        call_thread_callbacks(&m_list_b, this, false);
    }
}

u32 g_boot_once_a;
u32 g_boot_once_b;

struct boot_system {
    void *data;
    char pad8[0x14 - 8];
    u32 boot_cpu;
};
struct boot_partition {
    u64 pad0;
    boot_system *system;
    char pad10[0x28 - 0x10];
    void *data;
};
struct boot_cpu {
    boot_partition *partition;
    u32 id;
    char padc[0x18 - 0xc];
    void *data;

};

typedef void (*boot_system_init_hook)(u64 *status, boot_system *);
typedef void (*boot_partition_init_hook)(u64 *status, boot_partition *);
typedef void (*boot_cpu_init_hook)(u64 *status, boot_cpu *);
extern boot_system_init_hook const g_system_ctors[], g_system_ctors_end[];
extern char g_system_data[], g_system_data_end[];
extern boot_partition_init_hook const g_partition_ctors[], g_partition_ctors_end[];
extern char g_partition_data[], g_partition_data_end[];
extern boot_cpu_init_hook const g_cpu_ctors[], g_cpu_ctors_end[];
extern char g_cpu_data[], g_cpu_data_end[];

void lv1_thread_main(void (**fn)(u64), u64 arg, heap *h, stockpile *pool, auto_release_object **release)
{
    enable_per_cpu_heaps();
    ppe_context *ctx = current_context();
    boot_cpu *bc = (boot_cpu *)ctx->m_pcpu;
    lpar_ppe *p = ctx->m_owner;
    boot_partition *part = bc->partition;
    boot_system *sys = part->system;
    set_thread_allocator(h, pool, release);
    section_enter(t_sections, &t_section);
    if (__builtin_expect(spin_lock::swap(&g_boot_once_a, 1) == 0, 0))
        logger_init();
    if (__builtin_expect(spin_lock::swap(&g_boot_once_b, 1) == 0, 0))
        hv_log_init();
    p->m_barrier.wait();
    u64 failed = 0;
    if (__builtin_expect(sys->boot_cpu == bc->id, 0)) {
        boot_system_init_hook const *k, *end;
        char *start, *data_end;
        ADDR_QUAD(k, end, start, data_end, g_system_ctors, g_system_ctors_end,
                  g_system_data, g_system_data_end);
        void *data = std::malloc(data_end - start);
        if (__builtin_expect(data != 0, 1)) {
            sys->data = data;
            while (k != end)
                (*k++)(&failed, sys);
        } else {
            failed = 1;
        }
        if (__builtin_expect(failed != 0, 0))
            abend_memory_shortage();
    }
    p->m_barrier.wait();
    if (ctx->m_cpu == 0) {
        boot_partition_init_hook const *k, *end;
        char *start, *data_end;
        ADDR_QUAD(k, end, start, data_end, g_partition_ctors, g_partition_ctors_end,
                  g_partition_data, g_partition_data_end);
        void *data = std::malloc(data_end - start);
        if (__builtin_expect(data != 0, 1)) {
            part->data = data;
            while (k != end)
                (*k++)(&failed, part);
        } else {
            failed = 1;
        }
        if (__builtin_expect(failed != 0, 0))
            abend_memory_shortage();
    }
    p->m_barrier.wait();
    {
        boot_cpu_init_hook const *k, *end;
        char *start, *data_end;
        ADDR_QUAD(k, end, start, data_end, g_cpu_ctors, g_cpu_ctors_end,
                  g_cpu_data, g_cpu_data_end);
        void *data = std::malloc(data_end - start);
        if (__builtin_expect(data != 0, 1)) {
            bc->data = data;
            while (k != end)
                (*k++)(&failed, bc);
        } else {
            failed = 1;
        }
        if (__builtin_expect(failed != 0, 0))
            abend_memory_shortage();
    }
    p->m_barrier.wait();
    if (ctx->m_cpu == 0) {
        lpar_ppe_init_hook const *k, *end;
        char *start, *data_end;
        ADDR_QUAD(k, end, start, data_end, g_lpar_ppe_ctors, g_lpar_ppe_ctors_end,
                  g_lpar_ppe_data, g_lpar_ppe_data_end);
        void *data = std::malloc(data_end - start);
        if (__builtin_expect(data != 0, 1)) {
            p->m_shared_data = data;
            while (k != end)
                (*k++)(&failed, p);
        } else {
            failed = 1;
        }
        if (__builtin_expect(failed != 0, 0))
            abend_memory_shortage();
    }
    p->m_barrier.wait();
    {
        context_init_hook const *k, *end;
        char *start, *data_end;
        ADDR_QUAD(k, end, start, data_end, g_context_ctors, g_context_ctors_end,
                  g_context_data, g_context_data_end);
        void *data = std::malloc(data_end - start);
        if (__builtin_expect(data != 0, 1)) {
            ctx->m_r1592[0] = (u64)data;
            while (k != end)
                (*k++)(&failed, ctx);
        } else {
            failed = 1;
        }
        if (__builtin_expect(failed != 0, 0))
            abend_memory_shortage();
    }
    p->m_barrier.wait();
    section_msr(0xffff);
    run_boot_init_table();
    p->m_barrier.wait();
    if (bc->id == sys->boot_cpu)
        release_device_init_memory();
    ctx->m_flags[2] = 1;
    if (__builtin_expect(ctx->m_flags[1] != 0, 0)) {
        zeroed_lock g(&ctx->m_owner->m_partition->m_lock);
        ctx->m_flags[1] = 0;
        call_thread_callbacks(&ctx->m_list_b, ctx, false);
    }
    kick(ctx);
    __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(0UL) : "memory");
    section_leave(t_sections, &t_section);
    sub_10A4();
}
