#define PPE_TRACER_UNIT
#define SPIN_LOCK_LATE_LOCK
#include "ppe_tracer.h"
#include "section.h"
#include "event_port.h"
#include "hvcall_record.h"

#define TRACER_BUSY             2
#define TRACER_BAD_FREQUENCY    0x708C0769777C6304UL
#define TRACER_NOT_RUNNING      0x708C0769777C6302UL

struct tracer_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread tracer_thread_state t_hv_thread;

static inline u64 *hvcall_results()
{
    return (u64 *)((char *)&t_hv_thread + __builtin_offsetof(tracer_thread_state, out));
}

static inline u64 tls_of(u64 tp)
{
    u64 a;
    __asm__("add %0,%1,t_hv_thread@tls" : "=r"(a) : "b"(tp));
    return a;
}

struct ppe_threads {
    char pad0[32];
    char *tls[2];
};
class lpar_ppe : public auto_release_object {
public:
    char pad30[0x78 - 0x30];
    ppe_threads *m_threads;
};
extern __thread lpar_ppe *t_lpar_ppe;

struct ppe_regs {
    char pad0[8];
    char *regs;
};
struct ppe_controller {
    u32 pad0;
    u32 cpu;
    ppe_regs *state;
};
ppe_controller *ppe_irq_controller(lpar_ppe *l);
unsigned int cpu_limit();
unsigned int thread_count();

static inline periodic_tracer *caller_tracer(ppe_controller *c)
{
    periodic_tracer *t = 0;
    if (c->cpu < cpu_limit())
        t = g_periodic_tracer;
    return t;
}

u64 lv1_set_ppe_periodic_tracer_frequency(u64 frequency)
{
    hvcall_gate gate;
    lpar_ppe *l = t_lpar_ppe;
    periodic_tracer *t = caller_tracer(ppe_irq_controller(l));
    switch (t->set_target(l)) {
    case 0:
        break;
    case TRACER_BUSY:
        return (u32)-9;
    default:
        goto internal;
    }
    switch (t->set_frequency(frequency)) {
    case 0:
        return 0;
    case 5:
        return (u32)-11;
    case TRACER_BAD_FREQUENCY:
        return LV1_STATUS(1, -15);
    default:
    internal:
        return (u32)LV1_INTERNAL_ERROR;
    }
}

u64 lv1_start_ppe_periodic_tracer(u64 thread, u64 buffer, u64 size, u64 flags, u64 tag)
{
    hvcall_gate gate;
    if (__builtin_expect(thread >= thread_count(), 0))
        return LV1_STATUS(1, -17);
    lpar_ppe *l = t_lpar_ppe;
    ppe_controller *ctl = ppe_irq_controller(l);
    periodic_tracer *t = caller_tracer(ctl);
    if (__builtin_expect(t->set_target(l) == TRACER_BUSY, 0))
        return (u32)-9;
    tracer_config c;
    c.lpar = t_partition;
    c.context = tls_of(l->m_threads->tls[(u32)thread]);
    c.regs = ctl->state->regs;
    c.size = size;
    c.buffer = buffer;
    c.tag = tag;
    c.counters = 0;
    c.sample_regs = 0;
    c.any_state = 0;
    c.stop_when_full = 0;
    c.with_status = 0;
    u64 r = t->start(thread, c.set_flags(flags));
    switch (r) {
    case 0:
        return 0;
    case 1:
        return (u32)LV1_RESOURCE_SHORTAGE;
    case 0x708C0769777C6301UL:
        return LV1_STATUS(1, -11);
    case 0x708C0769777C6305UL:
        return LV1_STATUS(8, -19);
    case 0xDA1F64B37A7B7A01UL:
        return LV1_STATUS(6, -17);
    case 0xDA1F64B37A7B7A02UL:
        return LV1_STATUS(2, -23);
    case 0xDA1F64B37A7B7A03UL:
        return LV1_STATUS(4, -17);
    default:
        return (u32)LV1_INTERNAL_ERROR;
    }
}

u64 lv1_stop_ppe_periodic_tracer(u64 thread)
{
    hvcall_gate gate;
    if (__builtin_expect(thread >= thread_count(), 0))
        return LV1_STATUS(1, -17);
    lpar_ppe *l = t_lpar_ppe;
    periodic_tracer *t = caller_tracer(ppe_irq_controller(l));
    if (__builtin_expect(t->set_target(l) == TRACER_BUSY, 0))
        return (u32)-9;
    u64 count, overflow;
    u64 r;
    {
        spin_lock::late_lock g(&t->m_lock);
        overflow = 0;
        count = 0;
        r = t->stop(g, thread, &count, &overflow);
    }
    switch (r) {
    case 0:
        break;
    case TRACER_NOT_RUNNING:
        return LV1_STATUS(1, -11);
    default:
        return (u32)LV1_INTERNAL_ERROR;
    }
    u64 *out = hvcall_results();
    out[1] = overflow;
    out[0] = count;
    return 0;
}

HVCALL_RECORD(g_hvcall_240, 240, lv1_set_ppe_periodic_tracer_frequency);
HVCALL_RECORD(g_hvcall_241, 241, lv1_start_ppe_periodic_tracer);
HVCALL_RECORD(g_hvcall_242, 242, lv1_stop_ppe_periodic_tracer);
