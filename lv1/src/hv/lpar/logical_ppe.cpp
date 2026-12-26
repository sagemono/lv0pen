#define PPE_CONTEXT_UNIT
#define PPE_CONTEXT_OF_TLS
#include "memory_segment.h"
#include "hvcall.h"
#include "section.h"
#include "event_port.h"
#include "io_irq.h"
#include "ppe_context.h"
#include "console.h"
#include "loader_param.h"
#include "cpu.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "lpar.h"
#include "heap.h"
#include "thread_memory.h"
#include "logger.h"
#include "vas.h"
#include "unit_static.h"
#include "hvcall_record.h"
#include "unit_counter.h"

#define PLUG_INVALID            0x96095A03UL
#define PLUG_NOT_CONNECTED      0x96095A04UL
#define PLUG_NOT_RAISED         0x96095A05UL
#define PLUG_LINE_BUSY          0x96095A02UL
#define OBJECT_GOING            0x997997D2B58E3C01UL
#define OBJECT_GONE             0x997997D2B58E3C03UL

#define LV1_ILLEGAL_PARAMETER   (-17)
#define LV1_NO_PRIVILEGE        (-11)
#define LV1_BUSY                (-9)
#define LV1_DENIED_BY_POLICY    (-8)
#define LV1_CONSTRAINT          (-5)
#define LV1_ALIGNMENT_ERROR     (-23)

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

class thread_callback {
public:
    virtual ~thread_callback() { }
    virtual void invoke(ppe_context_data *ctx, bool stopped) = 0;
};
typedef callback_node<thread_callback> thread_callback_node;

class logical_ppe;
class ppe_callback {
public:
    virtual ~ppe_callback() { }
    virtual void invoke(logical_ppe *p, int event) = 0;
};
typedef callback_node<ppe_callback> ppe_callback_node;

template <class T> class member_thread_callback : public thread_callback {
public:
    T *m_obj;
    void (T::*m_fn)(ppe_context_data *ctx, bool stopped);

    member_thread_callback(T *obj, void (T::*fn)(ppe_context_data *, bool)) : m_obj(obj), m_fn(fn) { }
    void invoke(ppe_context_data *ctx, bool stopped) { (m_obj->*m_fn)(ctx, stopped); }
};

template <class T> class member_ppe_callback : public ppe_callback {
public:
    T *m_obj;
    void (T::*m_fn)(logical_ppe *p, int event);

    member_ppe_callback(T *obj, void (T::*fn)(logical_ppe *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(logical_ppe *p, int event) { (m_obj->*m_fn)(p, event); }
};

class segment_hold : public ppe_callback {
public:
    counted<memory_segment> m_segment;

    segment_hold(memory_segment *s) : m_segment(s)
    {
        if (s != 0)
            s->add_user();
    }
    ~segment_hold();
    void invoke(logical_ppe *p, int event);
};

struct ppe_schedule {
    u64 m_entry;
    u64 m_r8;
    u64 m_r16;
    ppe_schedule(u64 *status, logical_ppe *p);
};

class ppe_runtime;
class logical_ppe : public lpar_object {
public:
    char pad58[0x60 - 0x58];
    ppe_runtime *m_coobjects;
    spin_lock m_lock;
    lf_list m_on_event;
    struct threads {
        char pad0[0x20];
        u64 tp[2];
    } *m_threads;
    ppe_callback_node *m_bitmap_hold;
    char pad88[0xa8 - 0x88];
    u64 m_r168;
    u64 m_r176;
    char padb8[0xbc - 0xb8];
    int m_state;

    logical_ppe(u64 *status, lpar *p, void *cpus, u64 rmo, u64 rmo_size,
                u64 *heaps, u64 *pools, u64 *releases);
    ppe_context *context(unsigned int i) { return ppe_context::of(m_threads->tp[i]); }
};

u64 sub_2E0B64(logical_ppe *p, unsigned int thread, int line);
u64 sub_2E0B78(logical_ppe *p, unsigned int thread, int line);
u64 sub_2E0B8C(logical_ppe *p, unsigned int thread, int line, io_irq_outlet *o, int flags);
spin_lock *sub_2E0AC8(logical_ppe *p);

extern __thread logical_ppe *t_ppe;

static inline unsigned int this_thread()
{
    u64 ctrl;
    __asm__ volatile("mfspr %0,136" : "=r"(ctrl));
    unsigned int t;
    __asm__("cntlzw %0,%1" : "=r"(t) : "r"(ctrl));
    return t;
}

void abend_memory_shortage() __attribute__((noreturn));
long sub_2C4174(ppe_context *c);
void sub_2C6740(ppe_context *c);
void sub_2C68C4(ppe_context *c);
void sub_2C808C(void *sched);
void sub_2C7854(void *sched);
void *sub_2C7F00(spin_lock *l);
void sub_2C84F8(void *sched, ppe_schedule *s);
void sub_2C869C(void *sched, void *o, int a, int b, ppe_schedule *s);
void sub_2C7EEC(void *sched, int a, ppe_schedule *s);
void sub_2C8990();
long sub_2D2178(lpar *p, int order, int n, u64 sizes, lpar_object **out);
void sub_2C5190(lpar_ppe *ppe, void *as);

class time_variable : public auto_release_object {
public:
    struct slot { u64 time; int flags; } *m_slots;
    int m_count;
    int m_flags_count;

    time_variable(u64 *status, int n, int m);
};
extern id_table g_time_variables;
extern lf_list g_ppe_runtimes;
extern address_space *g_hv_address_space;
extern "C" char sub_28BC[];
extern __thread u64 t_syscall_vector;

extern const u64 g_ppe_irq_mask[4];

stockpile *boot_page_pool()
{
    return cpu_page_pool(0);
}

u64 raise_plug_line(u64 line)
{
    if (__builtin_expect(line > 255, 0))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    u64 r = sub_2E0B64(t_ppe, this_thread(), line);
    if (__builtin_expect(r == 0, 1))
        return 0;
    switch (r) {
    case PLUG_INVALID:
    case PLUG_NOT_CONNECTED:
        return LV1_STATUS(1, LV1_NO_ENTRY);
    case PLUG_NOT_RAISED:
        return LV1_STATUS(1, LV1_NO_PRIVILEGE);
    }
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

u64 raise_plug_line_kernel(u64 line)
{
    kernel_section s;
    return raise_plug_line(line);
}

u64 end_plug_line(u64 line)
{
    if (__builtin_expect(line > 255, 0))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    u64 r = sub_2E0B78(t_ppe, this_thread(), line);
    if (__builtin_expect(r == 0, 1))
        return 0;
    switch (r) {
    case PLUG_NOT_CONNECTED:
        return LV1_STATUS(1, LV1_NO_ENTRY);
    }
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

long context_state_kernel()
{
    kernel_section s;
    return sub_2C4174(current_context());
}

u64 set_interrupt_mask_kernel(u64 *mask)
{
    kernel_section s;
    current_context()->set_enabled(mask[0] & g_ppe_irq_mask[0], mask[1] & g_ppe_irq_mask[1],
                                   mask[2] & g_ppe_irq_mask[2], mask[3] & g_ppe_irq_mask[3]);
    return 0;
}

u64 get_pending_kernel(u64 *out)
{
    kernel_section s;
    current_context()->get_pending(out);
    return 0;
}

class ppe_runtime {
public:
    logical_ppe *m_ppe;
    memory_segment *m_rmo;
    void *m_sched;
    ppe_schedule *m_schedule;
    ppe_callback_node *m_on_event;
    thread_callback_node *m_on_thread[2];
    union {
        unsigned char m_stopped[8];
        u64 m_stopped_all;
    };
    bool m_started;

    ppe_runtime(u64 *status, logical_ppe *p);
    void on_thread(ppe_context_data *ctx, bool stopped);
    void teardown();
    void on_event(logical_ppe *p, int event);
};

void ppe_runtime::on_thread(ppe_context_data *ctx, bool stopped)
{
    u64 before = m_stopped_all;
    m_stopped[ctx->m_cpu] = !stopped;
    bool now = m_stopped_all != 0;
    if ((before != 0) != now) {
        ppe_schedule *s = m_schedule;
        if (s != 0) {
            if (now) {
                ((unsigned char *)s)[20] = 0;
                sub_2C808C(s);
            } else {
                ((unsigned char *)s)[20] = 1;
                sub_2C808C(s);
            }
            sub_2C7854(*(void **)((char *)m_sched + 64));
        }
    }
}

class ppe_segment_holder {
public:
    logical_ppe *m_ppe;
    spin_lock m_lock;
    ppe_callback_node *m_hold;

    ppe_segment_holder(logical_ppe *p) : m_ppe(p), m_lock(), m_hold(0) { }
    void set(memory_segment **s);
};

class ppe_segment_coobjects {
public:
    static ppe_segment_holder *associated_coobject(logical_ppe *p)
    {
        u64 a, b;
        ADDR_PAIR(a, b, sym_600050, sym_600000);
        return (ppe_segment_holder *)((u64)p->m_coobjects + a - b);
    }
    static void destruct(logical_ppe *p);
    static void construct(u64 &status, logical_ppe *p);
};

void ppe_segment_coobjects::destruct(logical_ppe *p)
{
    associated_coobject(p);
}

void ppe_segment_coobjects::construct(u64 &status, logical_ppe *p)
{
    new (associated_coobject(p)) ppe_segment_holder(p);
}

static spin_lock s_fast_time_warned;

long lv1_enable_fast_get_execution_time()
{
    hvcall_gate gate;
    if (__builtin_expect(s_fast_time_warned.m_word == 0, 0) && spin_lock::swap(&s_fast_time_warned.m_word, 1) == 0) {
        console_puts("WARNING: \"enable_fast_get_execution_time\" is deprecated\n");
        console_puts("LPAR#");
        put_long(t_partition->m_entry.m_id);
        g_console.set_base(16);
        console_puts(", PC:");
        put_long(t_context_data.m_r1280[0]);
        g_console.set_base(10);
        console_puts("\n");
    }
    t_context_data.m_flags[7] = 1;
    return 0;
}

ppe_callback_node *hold_segment(lf_list *l, memory_segment **s)
{
    return new (sizeof(segment_hold)) ppe_callback_node(l, (segment_hold *)0, *s);
}

void ppe_runtime::teardown()
{
    if (m_rmo != 0) {
        m_rmo->remove_user();
        memory_segment *s = m_rmo;
        m_rmo = 0;
        if (s != 0)
            s->release();
    }
    logical_ppe *p = m_ppe;
    if (m_on_event != 0) {
        p->m_on_event.remove(m_on_event);
        m_on_event = 0;
    }
    int n = sub_2BF2FC();
    for (int i = 0; i != n; i++) {
        thread_callback_node *t = m_on_thread[i];
        if (t != 0) {
            ((lf_list *)&p->context(i)->m_list_b)->remove(t);
            m_on_thread[i] = 0;
        }
    }
    if (m_sched != 0) {
        spin_lock::lock g(sub_2E0AC8(m_ppe));
        ppe_schedule *s = m_schedule;
        sub_2C84F8(sub_2C7F00(g.m_lock), s);
        if (s != 0) {
            if (s->m_r8 != 0)
                ((auto_release_object *)s->m_r8)->release();
            if (s->m_entry != 0)
                ((auto_release_object *)s->m_entry)->release();
            operator delete(s);
        }
        m_sched = 0;
        m_schedule = 0;
    }
}

void ppe_runtime::on_event(logical_ppe *p, int event)
{
    if (__builtin_expect(p->m_owner->m_system, 0)) {
        switch (event) {
        case 2:
            abend_memory_shortage();
        case 3:
            if (this_thread() != 0) {
                sub_2C6740(current_context());
            } else {
                lpar_object *as = 0;
                if (sub_2D2178(t_partition, 18, 0, 0, &as) != 0)
                    abend_memory_shortage();
                partition_object_publish(as);
                sub_2C5190(t_context_data.m_owner, *(void **)((char *)as + 0x78));
                g_hv_address_space = *(address_space **)((char *)as + 0x78);
                t_syscall_vector = (u64)sub_28BC;
                call_callbacks(&g_ppe_runtimes.m_head);
            }
            break;
        case 4:
            m_stopped[this_thread()] = 0;
            break;
        }
    } else {
        switch (event) {
        case 5:
            teardown();
            break;
        case 4:
            m_stopped[this_thread()] = 0;
            break;
        case 3:
            sub_2C8990();
            break;
        }
    }
}

class ppe_runtime_coobjects {
public:
    static ppe_runtime *associated_coobject(logical_ppe *p)
    {
        u64 a, b;
        ADDR_PAIR(a, b, sym_600000, sym_600000);
        return (ppe_runtime *)((u64)p->m_coobjects + a - b);
    }
    static void destruct(logical_ppe *p);
    static void construct(u64 &status, logical_ppe *p);
};

void ppe_runtime_coobjects::destruct(logical_ppe *p)
{
    ppe_runtime *r = associated_coobject(p);
    r->teardown();
    if (r->m_rmo != 0)
        r->m_rmo->release();
}

ppe_runtime::ppe_runtime(u64 *status, logical_ppe *p)
    : m_ppe(p), m_rmo(0), m_sched(0), m_schedule(0), m_on_event(0), m_started(false)
{
    m_on_thread[0] = 0;
    m_on_thread[1] = 0;
    m_stopped_all = 0;
    m_on_event = new (sizeof(member_ppe_callback<ppe_runtime>))
        ppe_callback_node(&p->m_on_event, (member_ppe_callback<ppe_runtime> *)0, this,
                          &ppe_runtime::on_event);
    if (m_on_event == 0 && *status == 0)
        *status = 1;
    int n = sub_2BF2FC();
    for (int i = 0; i != n; i++) {
        m_stopped[i] = 1;
        ppe_context *c = p->context(i);
        m_on_thread[i] = new (sizeof(member_thread_callback<ppe_runtime>))
            thread_callback_node((lf_list *)&c->m_list_b, (member_thread_callback<ppe_runtime> *)0,
                                 this, &ppe_runtime::on_thread);
    }
}

void ppe_runtime_coobjects::construct(u64 &status, logical_ppe *p)
{
    ppe_runtime *r = associated_coobject(p);
    if (r != 0)
        new (r) ppe_runtime(&status, p);
}

static inline void unlock(spin_lock::guard &g)
{
    __asm__ volatile("lwsync" ::: "memory");
    g.m_lock->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr) : "memory");
}

static inline void relock(spin_lock::guard &g)
{
retry:
    if (__builtin_expect(spin_lock::disable_and_swap(&g.m_lock->m_word) != 0, 0)) {
        __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr));
        __asm__ volatile("mr 1,1");
        while (__builtin_expect(g.m_lock->m_word != 0, 0))
            ;
        __asm__ volatile("mr 2,2");
        goto retry;
    }
}

void ppe_segment_holder::set(memory_segment **s)
{
    spin_lock::guard g(&m_lock);
    if (m_hold != 0)
        m_ppe->m_on_event.remove(m_hold);
    m_hold = hold_segment(&m_ppe->m_on_event, s);
}

segment_hold::~segment_hold()
{
    if (__builtin_expect(m_segment.get() != 0, 1)) {
        m_segment->remove_user();
        memory_segment *s = m_segment.get();
        m_segment.m_ptr = 0;
        if (s != 0)
            s->release();
    }
}

void segment_hold::invoke(logical_ppe *, int event)
{
    if (event == 5 && __builtin_expect(m_segment.get() != 0, 1)) {
        m_segment->remove_user();
        memory_segment *s = m_segment.get();
        m_segment.m_ptr = 0;
        if (s != 0)
            s->release();
    }
}

static inline u64 set_thread_mode(u64 mode)
{
    if (__builtin_expect(mode == (mode & 1), 1)) {
        section_msr(0);
        t_context_data.m_flags[5] = mode == 0;
        current_context()->check_wakeup();
        return 0;
    }
    return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
}

void set_thread_mode_kernel(u64 mode)
{
    kernel_section s;
    set_thread_mode(mode);
}

u64 create_time_variable_kernel(u64 n, u64 m, u64 *id)
{
    kernel_section s;
    if (n > 0x7FFFFFFE)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    if (m > 0x7FFFFFFE)
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    u64 status = 0;
    time_variable *v = new (std::nothrow) time_variable(&status, n, m);
    if (v == 0 || status != 0)
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    id_table *t = &g_time_variables;
    u64 i = 0;
    if (t->allocate(&i) != 0)
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    void **slot = &t->at(i);
    if (slot != 0)
        *slot = 0;
    v->add_ref();
    auto_release_object *old = (auto_release_object *)swap_pointer(&t->at(i), (void *)v);
    if (old != 0)
        old->release();
    *id = i;
    return 0;
}

extern char g_io_irq_outlet_class_[];

u64 connect_plug_line(u64 line, u64 outlet_id)
{
    if (line > 255)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    logical_ppe *ppe = t_ppe;
    lpar_object *o = find_object(outlet_id);
    if (o == 0 || o->m_class != g_io_irq_outlet_class_)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    io_irq_outlet *out = (io_irq_outlet *)o;
    bool valid;
    {
        spin_lock::lock g(&out->m_lock);
        valid = out->m_valid;
    }
    if (!valid)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 r = sub_2E0B8C(ppe, this_thread(), line, out, 0);
    switch (r) {
    case 0:
        return 0;
    case 1:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case PLUG_LINE_BUSY:
        return LV1_STATUS(1, LV1_DUPLICATE_ENTRY);
    case PLUG_INVALID:
        return LV1_STATUS(2, LV1_NO_ENTRY);
    case PLUG_NOT_CONNECTED:
        return LV1_STATUS(2, LV1_DUPLICATE_ENTRY);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

u64 connect_plug_line_kernel(u64 line, u64 outlet_id)
{
    kernel_section s;
    return connect_plug_line(line, outlet_id);
}

extern char g_logical_ppe_class[];
extern ppe_schedule *g_system_schedule;
extern const int g_reserved_order;
extern "C" char sub_28B0[], sub_28B4[];
partition_ppe *sub_2BF33C(int i);
int sub_2BF2F4();
release_pool *thread_memory_release(thread_memory *m);
u64 sub_2E0BA4(logical_ppe *p, unsigned int thread, u64 bitmap);

static inline lpar *owner_of(logical_ppe *p)
{
    return *(lpar **)((char *)p + 0x38);
}

class held_segment {
public:
    memory_segment *m_segment;

    held_segment(memory_segment *s) : m_segment(s)
    {
        s->add_ref();
        s->add_user();
    }
    ~held_segment()
    {
        if (m_segment != 0) {
            m_segment->remove_user();
            memory_segment *s = m_segment;
            m_segment = 0;
            if (s != 0)
                s->release();
        }
        if (m_segment != 0)
            m_segment->release();
    }
};

void start_system_ppe(logical_ppe *p)
{
    u64 status = 0;
    ppe_schedule *s = new (std::nothrow) ppe_schedule(&status, p);
    g_system_schedule = s;
    if (s == 0 || status != 0)
        abend_memory_shortage();
    void *sched = sub_2C7F00((spin_lock *)sub_2E0AC8(p));
    id_table *t = &g_time_variables;
    {
        ref<auto_release_object> none;
        if (t->reserve(0) == 0) {
            void **slot = &t->at(0);
            if (slot != 0) {
                *slot = 0;
                if (none.get() != 0)
                    none->add_ref();
                *slot = none.get();
            }
        }
    }
    time_variable *v = new (std::nothrow) time_variable(&status, 1, 1);
    if (v == 0)
        abend_memory_shortage();
    void **slot = &t->at(0);
    v->add_ref();
    auto_release_object *old = (auto_release_object *)swap_pointer(slot, (void *)v);
    if (old != 0)
        old->release();
    v->m_slots[0].time = 0x7FFFFFFFFFFFFFFFUL;
    v->m_slots[0].flags = 0;
    sub_2C869C(sched, v, 0, 0, s);
    spin_lock::lock g(t_partition->lock());
    spin_lock::lock g2(*(spin_lock **)sub_2BF304(0));
    ppe_runtime *r = p->m_coobjects;
    r->m_started = true;
    r->m_sched = (void *)s->m_entry;
    r->m_schedule = s;
    owner_of(r->m_ppe)->add_user(&g);
}

u64 construct_logical_ppe_kernel(u64 lpar_id, u64 rmo, u64 size, u64 cpu_set, u64 *id)
{
    kernel_section ks;
    if (rmo > 0x3FFFFFFFFFFFFFFFUL)
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (!valid_rm_size(size))
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
    if (rmo % size != 0)
        return LV1_STATUS(6, LV1_ILLEGAL_PARAMETER);
    if (cpu_set >= (unsigned int)sub_2BF2F4())
        return LV1_STATUS(8, LV1_NO_ENTRY);
    lpar *lp = (lpar *)table_get(g_partition_table, lpar_id);
    if (lp == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (lp->m_system)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    memory_segment *seg = segments_of(lp)->get_containing(rmo, 0);
    if (seg == 0)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (seg->m_class_name != g_memory_segment_kind || (seg->m_flags & 1) != 0)
        return LV1_STATUS(2, LV1_DENIED_BY_POLICY);
    if (seg->m_page_shift < 63 - (int)cntlzd(size))
        return LV1_STATUS(4, LV1_ALIGNMENT_ERROR);
    u64 real = 0;
    {
        spin_lock::guard g(&seg->m_lock);
        while (seg->m_done < seg->m_end) {
            unlock(g);
            seg->settle(seg->m_end);
            relock(g);
        }
        u64 r = seg->real_address(lp, rmo - seg->m_key, &real);
        if (r == OBJECT_GOING)
            return LV1_STATUS(2, LV1_NO_ENTRY);
        if (r == OBJECT_GONE)
            return LV1_STATUS(2, LV1_CONSTRAINT);
        if (r != 0)
            return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
    thread_memory *tm = thread_memory_for(lpar_id);
    if (tm == 0)
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    partition_ppe *cpus = sub_2BF33C(cpu_set);
    int n = sub_2BF2FC();
    release_pool *releases[2];
    stockpile *pools[2];
    heap *heaps[2];
    for (int i = 0; i != n; i++) {
        unsigned int cpu = cpus->m_cpus[i]->id;
        heaps[i] = tm->heap_of(cpu);
        pools[i] = tm->page_pool(cpu);
        releases[i] = thread_memory_release(tm);
        if (heaps[i] == 0 || pools[i] == 0 || releases[i] == 0)
            return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    }
    u64 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    section_msr(0);
    void *probe = allocate_pages(pools[0], 20);
    if (probe == 0) {
        section_msr(msr & 0xFFFF);
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    }
    free_pages(pools[0], (u64)probe, 20);
    u64 status = 0;
    logical_ppe *p = new (std::nothrow) logical_ppe(&status, lp, cpus, real, size,
                                                    (u64 *)heaps, (u64 *)pools, (u64 *)releases);
    if (p == 0 || status != 0) {
        section_msr(msr & 0xFFFF);
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    }
    section_msr(msr & 0xFFFF);
    ppe_runtime *r = p->m_coobjects;
    seg->add_user();
    if (!seg->accessible(owner_of(r->m_ppe)))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    seg->add_ref();
    memory_segment *was = r->m_rmo;
    r->m_rmo = seg;
    if (was != 0)
        was->release();
    void **slot = &lp->m_objects.at(p->m_entry.m_id);
    p->add_ref();
    auto_release_object *old = (auto_release_object *)swap_pointer(slot, (void *)p);
    if (old != 0)
        old->release();
    *id = p->m_entry.m_id;
    return 0;
}

static inline time_variable *time_variable_at(u64 id)
{
    id_table *t = &g_time_variables;
    int found = id <= t->last_id();
    time_variable *v = (time_variable *)(long)found;
    if (__builtin_expect(found, 1))
        v = (time_variable *)t->at(id);
    return v;
}

u64 set_execution_plan_kernel(u64 id)
{
    kernel_section ks;
    time_variable *v = time_variable_at(id);
    sub_2C869C(sub_2C7F00(*(spin_lock **)sub_2BF304(cpu_id())), v, 0, 0, g_system_schedule);
    return 0;
}

u64 set_time_variable_kernel(u64 id, u64 slot, u64 member, u64 time)
{
    kernel_section ks;
    time_variable *v = time_variable_at(id);
    if (__builtin_expect(slot >= (u64)(long)v->m_count, 0))
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(member >= (u64)(long)v->m_flags_count, 0))
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(time > 0x7FFFFFFFFFFFFFFEUL, 0))
        return LV1_STATUS(8, LV1_ILLEGAL_PARAMETER);
    time_variable::slot *s = &v->m_slots[(int)slot];
    s->time = time;
    s->flags = member;
    return 0;
}

logical_ppe *create_system_ppe(lpar *lp)
{
    u64 size = 0;
    heap *heaps[2] = { 0, 0 };
    stockpile *pools[2] = { 0, 0 };
    auto_release_object **releases[2] = { 0, 0 };
    bool given = loader_param_get(loader_params(), "pme.memory.size", &size);
    partition_ppe *cpus = sub_2BF33C(0);
    int n = sub_2BF2FC();
    heap *cpu_heaps[n];
    stockpile *pool;
    if (given) {
        if ((size & 0xFFF) != 0)
            abend("pme.memory.size is not a multiple of 4KB");
        int order = 64 - cntlzd(memory_size(loader_params()) - 1);
        u64 lists_size = buddy_allocator::metadata_size(order, 18, order);
        u64 pool_lists_size = buddy_allocator::metadata_size(order, 12, 18);
        buddy_allocator::list *lists = (buddy_allocator::list *)cpu_allocate(lists_size, 0);
        if (lists == 0)
            abend_memory_shortage();
        buddy_allocator *parent = (buddy_allocator *)cpu_allocate(sizeof(buddy_allocator), 0);
        if (parent == 0)
            abend_memory_shortage();
        new (parent) buddy_allocator(0, lists, order, 18, order);
        u64 *b = (u64 *)cpu_allocate(16, 0);
        if (b == 0)
            abend_memory_shortage();
        b[0] = size;
        b[1] = 0;
        buddy_allocator::list *pool_lists = (buddy_allocator::list *)cpu_allocate(pool_lists_size, 0);
        if (pool_lists == 0)
            abend_memory_shortage();
        pool = (stockpile *)cpu_allocate(sizeof(stockpile), 0);
        if (pool == 0)
            abend_memory_shortage();
        new (pool) stockpile(parent, (budget *)b, pool_lists);
        stockpile *from = cpu_page_pool(cpu_id());
        u64 left = size;
        while (left > 0x40000) {
            int order = 63 - cntlzd(0x40000);
            void *p = from->allocate(order);
            if (p == 0)
                abend_memory_shortage();
            left -= 0x40000;
            pool->add_region((u64)p, order);
        }
        while (left != 0) {
            int order = 63 - cntlzd(0x1000);
            void *p = from->allocate(order);
            if (p == 0)
                abend_memory_shortage();
            pool->add_region((u64)p, order);
            left -= 0x1000;
        }
        for (int i = 0; i != n; i++) {
            heap *h = new (cpu_allocate(1000, 0)) heap;
            cpu_heaps[i] = h;
            if (h == 0)
                abend_memory_shortage();
        }
        g_reserved_address = (u64)from->allocate(g_reserved_order);
        if (g_reserved_address == 0)
            abend_memory_shortage();
        g_reserved_size = 1UL << g_reserved_order;
    } else {
        pool = cpu_page_pool(cpu_id());
        for (int i = 0; i != n; i++)
            cpu_heaps[i] = cpu_heap(cpus->m_cpus[i]->id);
    }
    for (unsigned int i = 0; i < (unsigned int)n; i++) {
        heaps[i] = cpu_heaps[i];
        pools[i] = pool;
        releases[i] = cpu_release_pool(cpus->m_cpus[i]->id);
    }
    u64 status = 0;
    logical_ppe *p = new (std::nothrow) logical_ppe(&status, lp, cpus, 0, 0x4000000000UL,
                                                    (u64 *)heaps, (u64 *)pools, (u64 *)releases);
    if (p == 0 || status != 0)
        abend_memory_shortage();
    p->m_r168 = (u64)sub_28B0;
    p->m_r176 = 0x9000000000000000UL;
    int m = sub_2BF2FC();
    for (int i = 0; i != m; i++)
        p->context(i)->m_r496 = (u64)sub_28B4;
    void **slot = &lp->m_objects.at(p->m_entry.m_id);
    p->add_ref();
    auto_release_object *old = (auto_release_object *)swap_pointer(slot, (void *)p);
    if (old != 0)
        old->release();
    return p;
}

void boot_system_ppe(lpar *lp)
{
    start_system_ppe(create_system_ppe(lp));
}

u64 start_logical_ppe_kernel(u64 lpar_id, u64 ppe_id, int slot)
{
    kernel_section ks;
    lpar *lp = (lpar *)table_get(g_partition_table, lpar_id);
    if (lpar_id == 0 || lp == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar_object *o = (lpar_object *)table_get(&lp->m_objects, ppe_id);
    if (o == 0 || o->m_class != g_logical_ppe_class)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    logical_ppe *p = (logical_ppe *)o;
    if (p->m_coobjects->m_started)
        return LV1_STATUS(0, LV1_NO_PRIVILEGE);
    u64 status = 0;
    ppe_schedule *s = new (std::nothrow) ppe_schedule(&status, p);
    if (s == 0 || status != 0)
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    spin_lock::lock g(lp->lock());
    if (lp->m_state != 0)
        return LV1_STATUS(0, LV1_NO_PRIVILEGE);
    void *sched = sub_2C7F00((spin_lock *)sub_2E0AC8(p));
    spin_lock::lock g2((spin_lock *)sub_2E0AC8(p));
    sub_2C7EEC(sched, slot, s);
    ppe_runtime *r = p->m_coobjects;
    r->m_sched = (void *)s->m_entry;
    r->m_schedule = s;
    r->m_started = true;
    owner_of(p)->add_user(&g);
    return 0;
}

static inline u64 *hv_out() { return &t_context_data.m_r1280[9]; }

static inline logical_ppe *find_ppe(u64 id)
{
    lpar_object *o = find_object(id);
    logical_ppe *p = 0;
    if (o != 0 && o->m_class == g_logical_ppe_class)
        p = (logical_ppe *)o;
    if (__builtin_expect(p == 0, 0) || __builtin_expect(p->m_state != 1, 0))
        return 0;
    return p;
}

long lv1_hcall_98(u64 mode)
{
    hvcall_gate gate;
    u64 s;
    if (__builtin_expect((mode & 0x1F0003) != mode, 0) || __builtin_expect(((mode >> 16) & 0x1F) == 1, 0)) {
        s = LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    } else {
        t_context_data.m_owner->set_tscr(mode & 1, (mode & 2) != 0, (mode >> 16) & 0x1F);
        s = 0;
    }
    return s;
}

long lv1_get_logical_ppe_id()
{
    hvcall_gate gate;
    hv_out()[0] = ((lpar_object *)t_ppe)->m_entry.m_id;
    return 0;
}

long lv1_hcall_102()
{
    hvcall_gate gate;
    u64 *out = hv_out();
    *out = section_time_base();
    return 0;
}

long lv1_hcall_97(u64 on)
{
    hvcall_gate gate;
    u64 s;
    if (__builtin_expect(on == (on & 1), 1)) {
        t_context_data.m_owner->set_hid1_bit(on & 1);
        s = 0;
    } else {
        s = LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    }
    return s;
}

long lv1_hcall_134()
{
    hvcall_gate gate;
    dump_log();
    return 0;
}

long lv1_did_update_interrupt_mask(u64 ppe_id, u64 thread)
{
    hvcall_gate gate;
    logical_ppe *p = find_ppe(ppe_id);
    if (p == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(thread >= (unsigned int)sub_2BF2FC(), 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (__builtin_expect(p != t_ppe, 0) || __builtin_expect(t_context_data.m_cpu != thread, 0)) {
        spin_lock::lock g((spin_lock *)sub_2E0AC8(p));
        ppe_context *c = p->context(thread);
        c->poll_wakeup();
        g.release();
        __asm__ volatile("sync" ::: "memory");
        cpu_iic(c->m_pcpu->id)->set_priority(0);
    }
    return 0;
}

long lv1_end_of_interrupt_ext(u64 ppe_id, u64 thread, u64 line)
{
    hvcall_gate gate;
    logical_ppe *p = find_ppe(ppe_id);
    if (p == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(thread >= (unsigned int)sub_2BF2FC(), 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (__builtin_expect(line > 255, 0))
        return LV1_STATUS(4, LV1_NO_ENTRY);
    switch (sub_2E0B64(p, thread, line)) {
    case 0:
        return 0;
    case PLUG_INVALID:
    case PLUG_NOT_CONNECTED:
        return LV1_STATUS(4, LV1_NO_PRIVILEGE);
    case PLUG_NOT_RAISED:
        return LV1_STATUS(0, LV1_NO_PRIVILEGE);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

long lv1_disconnect_irq_plug_ext(u64 ppe_id, u64 thread, u64 line)
{
    hvcall_gate gate;
    logical_ppe *p = find_ppe(ppe_id);
    if (p == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(thread >= (unsigned int)sub_2BF2FC(), 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (__builtin_expect(line > 255, 0))
        return LV1_STATUS(4, LV1_NO_ENTRY);
    switch (sub_2E0B78(p, thread, line)) {
    case 0:
        return 0;
    case PLUG_NOT_CONNECTED:
        return LV1_STATUS(4, LV1_NO_PRIVILEGE);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

long lv1_connect_irq_plug_ext(u64 ppe_id, u64 thread, u64 line, u64 outlet_id, u64 reserved)
{
    hvcall_gate gate;
    logical_ppe *p = find_ppe(ppe_id);
    if (p == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(thread >= (unsigned int)sub_2BF2FC(), 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (__builtin_expect(line > 255, 0))
        return LV1_STATUS(4, LV1_NO_ENTRY);
    if (reserved != 0)
        return LV1_STATUS(16, LV1_NO_ENTRY);
    lpar_object *o = find_object(outlet_id);
    if (o == 0 || o->m_class != g_io_irq_outlet_class_)
        return LV1_STATUS(8, LV1_NO_ENTRY);
    io_irq_outlet *out = (io_irq_outlet *)o;
    bool valid;
    {
        spin_lock::lock g(&out->m_lock);
        valid = out->m_valid;
    }
    if (!valid)
        return LV1_STATUS(8, LV1_NO_ENTRY);
    u64 r = sub_2E0B8C(p, thread, line, out, 0);
    switch (r) {
    case 0:
        return 0;
    case 1:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case PLUG_LINE_BUSY:
        return LV1_STATUS(4, LV1_NO_PRIVILEGE);
    case PLUG_INVALID:
        return LV1_STATUS(8, LV1_NO_ENTRY);
    case PLUG_NOT_CONNECTED:
        return LV1_STATUS(8, LV1_NO_PRIVILEGE);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

long lv1_configure_irq_state_bitmap(u64 ppe_id, u64 thread, u64 address)
{
    hvcall_gate gate;
    lpar *lp = t_partition;
    logical_ppe *p = find_ppe(ppe_id);
    if (p == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(thread >= (unsigned int)sub_2BF2FC(), 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 bitmap = 0;
    if (address != 0) {
        if ((address & 7) != 0)
            return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
        memory_segment *seg = segments_of(lp)->get_containing(address, 0);
        if (seg == 0)
            return LV1_STATUS(4, LV1_NO_ENTRY);
        if (seg->m_class_name != g_memory_segment_kind || (seg->m_flags & 1) != 0
            || seg->m_size < address + 64 - seg->m_key)
            return LV1_STATUS(4, LV1_DENIED_BY_POLICY);
        spin_lock::guard g(&seg->m_lock);
        while (seg->m_done < seg->m_end) {
            unlock(g);
            seg->settle(seg->m_end);
            relock(g);
        }
        if (!seg->accessible(lp))
            return LV1_STATUS(4, LV1_NO_ENTRY);
        u64 r = seg->real_address(lp, address - seg->m_key, &bitmap);
        if (r != 0) {
            if (r == OBJECT_GOING)
                return LV1_STATUS(4, LV1_NO_ENTRY);
            if (r == OBJECT_GONE)
                return LV1_STATUS(4, LV1_CONSTRAINT);
            return LV1_STATUS(0, LV1_INTERNAL_ERROR);
        }
        ppe_callback_node *n;
        {
            held_segment h(seg);
            n = hold_segment(&p->m_on_event, &h.m_segment);
        }
        p->m_bitmap_hold = n;
    } else {
        ppe_callback_node *n = p->m_bitmap_hold;
        if (n == 0)
            return LV1_STATUS(0, LV1_NO_PRIVILEGE);
        p->m_on_event.remove(n);
        p->m_bitmap_hold = 0;
    }
    u64 r = sub_2E0BA4(p, thread, bitmap);
    if (r == 5)
        return LV1_STATUS(0, LV1_NO_PRIVILEGE);
    if (r == 7)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (r != 0)
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    return 0;
}

long lv1_hcall_73(u64 reserved, u64 a, u64 b, u64 c, u64 d)
{
    hvcall_gate gate;
    u64 s;
    if (__builtin_expect(reserved == 0, 1)) {
        s = 0;
        current_context()->set_enabled(a, b, c, d);
    } else {
        s = LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    }
    return s;
}

long lv1_end_of_interrupt(u64 line)
{
    hvcall_gate gate;
    return raise_plug_line(line);
}

long lv1_detect_pending_interrupts(u64 reserved)
{
    hvcall_gate gate;
    u64 s;
    if (__builtin_expect(reserved == 0, 1)) {
        s = 0;
        current_context()->get_pending(hv_out());
    } else {
        s = LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    }
    return s;
}

long lv1_disconnect_irq_plug(u64 line)
{
    hvcall_gate gate;
    return end_plug_line(line);
}

long lv1_connect_irq_plug(u64 line, u64 outlet_id)
{
    hvcall_gate gate;
    return connect_plug_line(line, outlet_id);
}

long lv1_select_virtual_address_space(u64 vas_id)
{
    hvcall_gate gate;
    address_space *as;
    if (vas_id == 0) {
        as = lv1_address_space();
    } else {
        lpar_object *o = find_object(vas_id);
        if (o == 0 || o->m_class != g_memory_region_class || o == 0
            || !((vas *)o)->is_mappable())
            return LV1_STATUS(1, LV1_NO_ENTRY);
        as = ((vas *)o)->m_space;
    }
    t_context_data.m_owner->set_address_space(as);
    return 0;
}

long lv1_get_virtual_address_space_id_of_ppe()
{
    hvcall_gate gate;
    u64 *tls = (u64 *)&t_context_data;
    const int out = __builtin_offsetof(ppe_context_data, m_r1280[9]) / 8;
    vas *v = current_vas();
    if (__builtin_expect(v != 0, 1)) {
        tls[out] = v->m_entry.m_id;
        tls[out + 1] = v->m_htab_order;
        tls[out + 2] = v->m_lp_count;
        tls[out + 3] = v->m_lp_sizes;
    } else {
        tls[out] = 0;
    }
    return 0;
}

long lv1_hcall_5()
{
    hvcall_gate gate;
    __asm__ volatile("mtspr 152,%0" : : "r"(0xC00000UL));
    return 0;
}

long lv1_set_dabr(u64 dabr, u64 control)
{
    hvcall_gate gate;
    u64 s;
    if (__builtin_expect((control & 0xB) != control, 0) || __builtin_expect((control & 7) == 0, 0)) {
        s = LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    } else {
        current_context()->set_dabr(dabr, control);
        s = 0;
    }
    return s;
}

long lv1_pause(u64 mode)
{
    hvcall_gate gate;
    section_msr(0);
    return set_thread_mode(mode);
}

long lv1_hcall_8()
{
    hvcall_gate gate;
    hv_out()[0] = current_context()->run_time();
    return 0;
}

long lv1_configure_execution_time_variable(u64 address)
{
    hvcall_gate gate;
    lpar *lp = t_partition;
    logical_ppe *ppe = t_ppe;
    if ((address & 7) != 0)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    memory_segment *seg = segments_of(lp)->get_containing(address, 0);
    if (seg == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (seg->m_class_name != g_memory_segment_kind || (seg->m_flags & 1) != 0
        || seg->m_size < address + 8 - seg->m_key)
        return LV1_STATUS(1, LV1_DENIED_BY_POLICY);
    u64 *var = 0;
    {
        spin_lock::guard g(&seg->m_lock);
        while (seg->m_done < seg->m_end) {
            unlock(g);
            seg->settle(seg->m_end);
            relock(g);
        }
        if (!seg->accessible(lp))
            return LV1_STATUS(1, LV1_NO_ENTRY);
        u64 r = seg->real_address(lp, address - seg->m_key, (u64 *)&var);
        if (r != 0) {
            if (r == OBJECT_GOING)
                return LV1_STATUS(1, LV1_NO_ENTRY);
            if (r == OBJECT_GONE)
                return LV1_STATUS(1, LV1_CONSTRAINT);
            return LV1_STATUS(0, LV1_INTERNAL_ERROR);
        }
        ppe_segment_holder *h = ppe_segment_coobjects::associated_coobject(ppe);
        held_segment held(seg);
        h->set(&held.m_segment);
    }
    t_context_data.m_r1544[3] = (u64)var;
    u64 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    section_msr(0);
    *var = t_context_data.m_run_start - t_context_data.m_run_time;
    section_msr(msr & 0xFFFF);
    return 0;
}

lf_list g_ppe_runtimes;
HVCALL_RECORD(g_hvcall_102, 102, lv1_hcall_102);
HVCALL_RECORD(g_hvcall_69, 69, lv1_get_logical_ppe_id);
HVCALL_RECORD(g_hvcall_75, 75, lv1_enable_fast_get_execution_time);
HVCALL_RECORD(g_hvcall_77, 77, lv1_configure_execution_time_variable);
HVCALL_RECORD(g_hvcall_8, 8, lv1_hcall_8);
HVCALL_RECORD(g_hvcall_9, 9, lv1_pause);
HVCALL_RECORD(g_hvcall_96, 96, lv1_set_dabr);
HVCALL_RECORD(g_hvcall_5, 5, lv1_hcall_5);
HVCALL_RECORD(g_hvcall_4, 4, lv1_get_virtual_address_space_id_of_ppe);
HVCALL_RECORD(g_hvcall_7, 7, lv1_select_virtual_address_space);
HVCALL_RECORD(g_hvcall_28, 28, lv1_connect_irq_plug);
HVCALL_RECORD(g_hvcall_29, 29, lv1_disconnect_irq_plug);
HVCALL_RECORD(g_hvcall_26, 26, lv1_detect_pending_interrupts);
HVCALL_RECORD(g_hvcall_27, 27, lv1_end_of_interrupt);
HVCALL_RECORD(g_hvcall_73, 73, lv1_hcall_73);
HVCALL_RECORD(g_hvcall_11, 11, lv1_configure_irq_state_bitmap);
HVCALL_RECORD(g_hvcall_12, 12, lv1_connect_irq_plug_ext);
HVCALL_RECORD(g_hvcall_17, 17, lv1_disconnect_irq_plug_ext);
HVCALL_RECORD(g_hvcall_30, 30, lv1_end_of_interrupt_ext);
HVCALL_RECORD(g_hvcall_31, 31, lv1_did_update_interrupt_mask);
HVCALL_RECORD(g_hvcall_134, 134, lv1_hcall_134);
HVCALL_RECORD(g_hvcall_97, 97, lv1_hcall_97);
HVCALL_RECORD(g_hvcall_98, 98, lv1_hcall_98);
u64 g_time_variables_status;
id_table g_time_variables(&g_time_variables_status, 8, 6, std::max(6, real_address_bits()));
static logical_ppe_unit s_logical_ppe_unit;
static iosys_unit s_iosys_unit;
