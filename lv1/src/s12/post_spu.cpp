#define POST_SPU_INIT
#include "isolated_spe.h"
#include "ppe_context.h"
#include "cellos_std.h"
#include "console.h"
#include "post.h"
#include "linear_table.h"
#include "memory_region.h"
#include "heap.h"
#include "logger.h"
#include "loader_param.h"
#include "cpu.h"
#include "address_space.h"

#define REG64(base, off)    (*(volatile u64 *)((char *)(base) + (off)))
#define REG32(base, off)    (*(volatile u32 *)((char *)(base) + (off)))

static inline void eieio()
{
    __asm__ volatile("eieio" ::: "memory");
}

struct plain_ref {
    auto_release_object *m_ptr;

    plain_ref() : m_ptr(0) { }
    plain_ref(const plain_ref &o) : m_ptr(0)
    {
        if (o.m_ptr != 0)
            o.m_ptr->add_ref();
        m_ptr = o.m_ptr;
    }
    ~plain_ref()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
};

void partition_table_init()
{
    u64 status = 0;
    linear_table_detail::table *t = new (std::nothrow)
        linear_table_detail::table(&status, 8, 6, std::max(6, real_address_bits()));
    if (t == 0 || status != 0)
        abend_memory_shortage();
    plain_ref none;
    g_partition_table = t;
    if (t->reserve(0) == 0)
        new (&t->at(0)) plain_ref(none);
}

void post_spu_nop()
{
}

struct hcall_233_table {
    u32 m_cpu;
    u32 pad4;
    u64 *m_word[7];
};
extern hcall_233_table *g_hcall_233_table;

void hcall_233_table_init()
{
    u32 cpu = *(u32 *)((char *)(unsigned long)current_context()->m_pcpu->pad0 + 4);
    hcall_233_table *t = new (std::nothrow) hcall_233_table;
    if (t != 0) {
        t->m_cpu = cpu;
        t->m_word[0] = 0;
        t->m_word[1] = 0;
        t->m_word[2] = 0;
        t->m_word[3] = 0;
        t->m_word[4] = 0;
        t->m_word[5] = 0;
        t->m_word[6] = 0;
    }
    g_hcall_233_table = t;
}

void spe_objects_init()
{
    spe_pool_init();
    construct_spu_objects();
}

spe_hw::spe_hw(u64 id, char *ps, char *priv1)
{
    *(u64 *)pad0 = id;
    m_ps = (u64)ps;
    m_priv1 = (u64)priv1;
}

void spe_delay();

void physical_spe::initialize()
{
    spe_hw *hw = &m_hw;
    if (REG32(hw->m_ps, 0x44024) & 1) {
        REG32(hw->m_ps, 0x4401c) = 0;
        do {
            spe_delay();
            eieio();
        } while (REG32(hw->m_ps, 0x44024) & 1);
    }
    REG32(hw->m_ps, 0x44034) = 0;
    REG64(hw->m_priv1, 0x900) = 5;
    hw->mask_interrupts();
    REG64(hw->m_priv1, 0x180) = 0x100E100E100E0000UL;
    REG64(hw->m_priv1, 0x600) = 0;
    REG64(hw->m_ps, 0x64078) = 0;
    hw->load_registers(0, 5);
    REG64(hw->m_ps, 0x63000) = 1;
    hw->wait_any(0x300);
    REG64(hw->m_ps, 0x63000) = 0x8000;
    hw->wait_all(0x3000000);
    hw->load_registers(6, 6);
    REG64(hw->m_priv1, 0) = 33;
    REG64(hw->m_ps, 0x63000) = 0x100000000UL;
    hw->wait_clear(0x300);
    hw->load_registers(7, 8);
    hw->load_registers(10, 11);
    hw->load_registers(9, 9);
    for (u64 n = hw->stopped(); n != 0; n--) {
        eieio();
        (void)REG64(hw->m_ps, 0x64000);
    }
    REG64(hw->m_ps, 0x64040) = 0;
    REG64(hw->m_ps, 0x64058) = 0x3FFFF;
    REG32(hw->m_ps, 0x43204) = 0;
    REG32(hw->m_ps, 0x4321c) = 0;
    hw->load_registers(12, 14);
    hw->clear_interrupt_status();
    hw->clear_slbs();
    hw->invalidate_tlb();
    REG64(hw->m_priv1, 0x710) = 0;
    REG64(hw->m_priv1, 0x610) = 0;
    hw->clear_allocation_enable();
}

struct spu_info {
    u32 m_index;
    u32 m_unit_id;
    void *m_root;
    char *m_ps;
    char *m_priv1;
    bool m_usable;
    bool m_system;
    u32 m_reserved;
};

extern physical_spe *g_physical_spes[8];
void iic_set_handler(iic *c, u64 source, void (*fn)(), u64 arg);
void spe_notify_handler(void *, u64 status, logical_spe *c);
struct spu_management_vpu;
void spu_management_vpu_entry(spu_management_vpu *v);

class idle_entity : public auto_release_object {
public:
    char pad30[0x58 - 0x30];
    idle_entity(void *partition, int prio);
};

struct idle_slot {
    auto_release_object *m_ptr;
    void set(auto_release_object *e)
    {
        if (e != 0)
            e->add_ref();
        auto_release_object *old = m_ptr;
        m_ptr = e;
        if (old != 0)
            old->release();
    }
};

physical_spe::physical_spe(const spu_info *info, void *partition, int kind, int *status)
    : spe_hw(0), m_hw(info->m_index, info->m_ps, info->m_priv1)
{
    char *self = (char *)this;
    g_physical_spes[info->m_index] = this;
    if (kind == 1) {
        heap *heaps[2];
        stockpile *pools[2];
        auto_release_object **releases[2];
        int n = sub_2BF2FC();
        for (unsigned int i = 0; i != (unsigned int)n; i++) {
            heap *h = new (std::nothrow) heap;
            heaps[i] = h;
            if (__builtin_expect(h == 0, 0))
                abend("memory shortage");
            pools[i] = cpu_page_pool(i);
            releases[i] = cpu_release_pool(i);
        }
        partition_ppe *part = *(partition_ppe **)sub_2BF304(0);
        u64 hrmor;
        __asm__ volatile("mfspr %0,313" : "=r"(hrmor));
        lpar_ppe *ppe = create_lpar_ppe(part, hrmor, 0x4000000000UL,
                                        (u64)(void *)spu_management_vpu_entry, (u64)this,
                                        heaps, pools, releases);
        *(lpar_ppe **)self = ppe;
        if (__builtin_expect(ppe == 0, 0)) {
            *status = -2;
            return;
        }
        auto_release_object *e = new (std::nothrow) idle_entity(*(void **)sub_2BF304(0), 0);
        idle_slot *idle = (idle_slot *)&m_ps;
        idle->set(e);
        e = idle->m_ptr;
        if (e == 0)
            abend("memory shortage");
        {
            spin_lock::lock g((spin_lock *)part);
            *(lpar_ppe **)((char *)e + 72) = *(lpar_ppe **)self;
        }
    }
    iic_set_handler(cpu_iic(0), info->m_unit_id, (void (*)())(void *)spe_notify_handler, (u64)this);
    *status = 0;
    initialize();
}

void spe_pool::add(physical_spe *spe, int kind)
{
    u64 n = m_count;
    m_spes[n] = spe;
    m_kinds[n] = kind;
    m_count = n + 1;
}

extern spe_pool g_spe_pool_object;
extern spe_pool *g_spe_pool_cell;

void spe_pool_init()
{
    new (&g_spe_pool_object) spe_pool;
    g_spe_pool_cell = &g_spe_pool_object;
}

extern lpar *g_lv1_partition;

class real_segment : public memory_region {
public:
    real_segment(u64 *status, lpar *p);
    ~real_segment();
    bool accessible(lpar *p);
    u64 query(lpar *p, u64 address, int access, bool write, u64 *real);
    u32 rights(lpar *p, u64 offset);
    u64 real_address(lpar *p, u64 address, u64 *real);
};

void create_lv1_repository_nodes();
void create_iosys_nodes();
void boot_system_ppe(lpar *lp);

void lv1_partition_init()
{
    u64 status = 0;
    lpar *lp = new (std::nothrow) lpar(&status, 1);
    g_lv1_partition = lp;
    if (lp == 0 || status != 0)
        abend_memory_shortage();
    lp->m_system = true;
    real_segment *seg = new (std::nothrow) real_segment(&status, g_lv1_partition);
    if (seg == 0 || status != 0)
        abend_memory_shortage();
    segments_of(g_lv1_partition)->set(*(u64 *)((char *)seg + 80), seg);
    create_lv1_repository_nodes();
    create_iosys_nodes();
    boot_system_ppe(g_lv1_partition);
}

u64 get_spu_id(u64 index);
unsigned int get_spu_count();

extern iso_slot g_iso_slot_object;

void construct_spu_objects()
{
    u64 bp = bp_base(loader_params()) + 0x510000;
    *(volatile u64 *)((bp - 26504) | 1UL << 63) = 2;
    *(volatile u64 *)((bp - 26520) | 1UL << 63) = 0x0101010101010101UL;
    *(volatile u64 *)((bp - 26512) | 1UL << 63) = 0;
    *(volatile u64 *)((bp - 26552) | 1UL << 63) = 0x0707070707070707UL;
    *(volatile u64 *)((bp - 26544) | 1UL << 63) = 0;
    iso_scheduler_init();
    g_iso_slot_object.m_holder = 0;
    g_iso_slot = &g_iso_slot_object;
    g_iso_slot_object.m_spe = 0;
    if (get_spu_count() == 0)
        return;
    void *part = sub_2BF304(0);
    for (unsigned int i = 0; i < get_spu_count(); ) {
        const spu_info *info = (const spu_info *)get_spu_id(i);
        int status;
        if (info->m_system) {
            physical_spe *p = (physical_spe *)operator new(72, std::nothrow);
            if (p == 0 || (new (p) physical_spe(info, part, 1, &status), status != 0))
                abend("FAIL: construction of a SPU objs");
            i++;
            g_spe_pool_cell->add(p, 2);
            g_iso_scheduler->set_spe(p);
            g_iso_slot->m_spe = p;
        } else {
            physical_spe *p = (physical_spe *)operator new(72, std::nothrow);
            if (p == 0 || (new (p) physical_spe(info, part, 0, &status), status != 0))
                abend("FAIL: construction of a SPU objs");
            i++;
            g_spe_pool_cell->add(p, 1);
        }
    }
}

iso_queue::iso_queue()
{
    m_tail.m_prev = &m_head;
    m_head.m_next = &m_tail;
}

void iso_scheduler::set_spe(physical_spe *spe)
{
    m_spe = spe;
}

extern iso_scheduler g_iso_scheduler_object;

void iso_scheduler_init()
{
    new (&g_iso_scheduler_object) iso_scheduler;
    g_iso_scheduler = &g_iso_scheduler_object;
}
