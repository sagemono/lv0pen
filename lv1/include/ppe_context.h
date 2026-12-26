#ifndef LV1_PPE_CONTEXT_H
#define LV1_PPE_CONTEXT_H

#include "address_space.h"
#include "section.h"
#include "io_irq.h"

int sub_2BF2FC();
u64 hv_stack_size();
u64 interrupt_stack_size();
u64 lv1_scheduler(unsigned int cpu);
struct cpu_info {
    u64 pad0;
    u64 interrupt_stack;

#ifdef POST_BOOT_INIT
    cpu_info(struct cpu_slot *slot);
#endif
};
cpu_info *get_cpu_info(unsigned int cpu);

class lpar_ppe;

struct hv_timer {
    u64 deadline;
    void (*fn)(u64);
    u64 arg;
};
struct hv_timers {
    u64 pad0[4];
    hv_timer m_timers[3];

    void set_hdec();
};

struct ppe_barrier {
    u64 m_state;
    u32 m_count;

    void wait()
    {
        u64 v, gen;
        __asm__ volatile("lwsync" ::: "memory");
        u64 last = m_count + 0xFFFFFFFFUL;
        __asm__ volatile("1: ldarx %0,0,%2\n\tcmplwi %0,1\n\tble- 2f\n\taddi %0,%0,-1\n\t"
                         "stdcx. %0,0,%2\n\tbne- 1b\n\tmr 1,1\n\trldicl %1,%0,32,32\n"
                         "3:\tlwz %0,0(%2)\n\tcmplw %0,%1\n\tbeq- 3b\n\tmr 2,2\n\tb 4f\n"
                         "2:\tadd %0,%0,%3\n\tstdcx. %0,0,%2\n\tbne- 1b\n4:\tisync"
                         : "=&r"(v), "=&r"(gen) : "b"(&m_state), "r"(last) : "cr0", "memory");
    }
};

struct ppe_cpu {
    u64 pad0;
    u32 id;
};
struct partition_ppe {
    spin_lock m_lock;
    char pad4[0x10 - 4];
    ppe_cpu **m_cpus;
    char *m_r24;
};

void sw_timer_init(void *timer, u64 deadline, void (*fn)(), void *arg);
#ifdef HV_TIMER_UNIT
int timer_list_remove(void *list, void *timer);
#else
bool timer_list_remove(void *list, void *timer);
#endif
void sw_timer_fini(void *timer);
void timer_list_add(void *list, void *timer);
extern "C" char sub_2660[];

struct ppe_context_data {
    u64 m_r0_init;
    u64 m_ctr;
    u64 m_srr0;
    u64 m_srr1;
    u64 m_xer;
    u64 m_lr;
    u32 m_cr;
    u32 m_dsisr;
    u64 m_dar;
    u64 m_srr0_reg;
    u64 m_srr1_reg;
    u64 m_deadline_c;
    u64 m_r88[5];
    u64 m_gpr[32];
    u64 m_spr[14];
    u64 m_r496;
    u64 m_lpcr;
    u64 m_fpr[32];
    u64 m_vr[64];
    u64 m_r1280[16];
    u64 m_fpscr;
    u32 m_vrsave;
    u32 m_vscr;
    u64 m_vector_entry;
    u64 m_scratch[6];
    u64 m_interrupt_stack;
    u64 m_stack;
    lpar_ppe *m_owner;
    hv_timers *m_timers;
    cpu_info *m_cpu_info;
    u64 m_run_time;
    u64 m_run_start;
    u64 *m_stats;
    u64 m_r1544[4];
    struct ppe_cpu *m_pcpu;
    iic *m_iic;
    u64 m_r1592[8];
    char m_timer[0x28];
    u64 m_pending[4];
    u64 *m_pending_out;
    u64 *m_enabled;
    u64 m_pending_buf[4];
    u64 m_enabled_buf[4];
    u64 m_list_a;
    u64 m_list_b;
    bool m_flags[12];
    unsigned char m_cpu_mask;
    unsigned char m_cpu;
    unsigned char m_r1838;
};

class ppe_context : public ppe_context_data {
public:

    ppe_context(u64 *status, lpar_ppe *owner, unsigned int cpu, u64 lpcr, u64 entry,
                u64 arg, heap *h, stockpile *pool, auto_release_object **release);
    ~ppe_context();
    void set_enabled(u64 a, u64 b, u64 c, u64 d);
    void clear_flag_1832();
    void set_flag_1833();
    bool flag_1833();
    u64 get_register(int n);
    void set_dabr(u64 dabr, u64 dabrx);
    bool take_pending(int bit);
    void get_pending(u64 *out);
    void set_pending_buffer(u64 *buf);
    void run_callbacks();
    u64 run_time();
    void check_pending();
    void check_pending_if_idle();
    void teardown();
    void resume();
    void suspend();
    bool raise(int bit);
    void wake();
    void check_wakeup();
    void poll_wakeup();
    bool any_pending()
#ifdef PPE_CONTEXT_UNIT
        const
#endif
    {
#ifdef PPE_CONTEXT_UNIT
        for (u64 i = 0; i < 4; i++)
#else
        for (int i = 0; i < 4; i++)
#endif
            if (m_enabled[i] & m_pending[i])
                return true;
        return false;
    }

#ifdef PPE_CONTEXT_OF_TLS
    static ppe_context *of(u64 tp)
    {
        ppe_context *c;
#ifdef PPE_CONTEXT_OF_VOLATILE
        __asm__ volatile("add %0,%1,t_context_data@tls" : "=r"(c) : "b"(tp));
#else
        __asm__("add %0,%1,t_context_data@tls" : "=r"(c) : "b"(tp));
#endif
        return c;
    }
#ifdef PPE_CONTEXT_TP
    u64 tp()
    {
        u64 off;
        __asm__ volatile("add %0,0,t_context_data@tls" : "=r"(off));
        return (u64)this - off;
    }
#endif
#else
    static ppe_context *of(u64 tp) { return (ppe_context *)(tp - 0x6F80); }
#endif
};

class context_callback {
public:
    virtual ~context_callback() { }
    virtual void invoke() = 0;
};
typedef callback_node<context_callback> context_callback_node;

static inline void call_callbacks(u64 *head)
{
    u64 *prev = head;
    u64 cur = *prev;
#ifdef PPE_CONTEXT_UNIT
    while (__builtin_expect(cur != 0, 1)) {
#else
    while (cur != 0) {
#endif
        context_callback_node *n = (context_callback_node *)(cur & ~1UL);
        u64 next = n->m_next;
#ifdef PPE_CONTEXT_UNIT
        if (__builtin_expect(next & 1, 0)) {
#else
        if (next & 1) {
#endif
            next &= ~1UL;
            if (lf_list::compare_and_swap(prev, cur, next) != cur) {
                prev = head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        n->callback()->invoke();
        cur = next;
    }
}

extern __thread ppe_context_data t_context_data;
extern __thread u64 t_interrupt_time;
static inline ppe_context *current_context() { return (ppe_context *)&t_context_data; }

class lpar_ppe {
public:
    ppe_barrier m_barrier;
    u32 m_ctrl;
    lf_list m_list;
    u64 m_tp[2];
    address_space *m_current;
    address_space *m_space;
    partition_ppe *m_partition;
    u64 m_rmor;
    u64 m_r80;
    u64 m_r88;
    void *m_r96;
    u64 m_hid6;
    u64 m_hid1;
    u64 m_tscr;
    u32 m_r128;
    void *m_shared_data;
    void *m_start_status;

    lpar_ppe(u64 *status, partition_ppe *partition, u64 rmor);
    ~lpar_ppe();
    ppe_context *context(unsigned int i) { return ppe_context::of(m_tp[i]); }
    void switch_address_space();
    void enter_address_space(address_space *as);
    void set_address_space(address_space *as);
    void set_tscr(bool a, bool b, int c);
    void set_hid6_high(u64 v);
    void set_hid1_low(u64 v);
    void set_hid1_bit(bool on);
};

struct ppe_slot {
    u64 pad0;
    lpar_ppe *m_next;
    address_space *m_space;
    lpar_ppe *m_lpar;

#ifdef POST_BOOT_INIT
    ppe_slot(char *owner);
    hv_timer *add_timer(void (*const &fn)(u64), u64 arg);
#endif
};
void ppe_slot_set(ppe_slot *s, lpar_ppe *p);
void ppe_slot_switch(ppe_slot *s, lpar_ppe *p);

struct hw_thread {
    u64 pad0[2];
    address_space *m_space;
    u64 m_owner;
};
struct hw_thread_save {
    u64 pad0[2];
    u32 m_run;
};
void hw_thread_enter(hw_thread *t, hw_thread_save *save);

lpar_ppe *create_lpar_ppe(partition_ppe *partition, u64 rmor, u64 rm_size, u64 entry, u64 arg,
                          heap **heaps, stockpile **pools, auto_release_object ***releases);

#endif
