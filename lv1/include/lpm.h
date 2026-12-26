#ifndef LV1_LPM_H
#define LV1_LPM_H

#include "hvcall.h"
#include "event_port.h"
#include "spin_lock.h"

#ifndef LV1_LPM_SIGNAL_H
struct __attribute__((packed, aligned(8))) lpm_signal_setting {
    u64 m_signal;
    u64 m_x08;
    u64 m_x10;
    u64 m_x18;
    u64 m_x20;
    u64 m_bit;
    u64 m_x30;
    unsigned char m_code;
    unsigned char m_value;

    lpm_signal_setting()
        : m_signal(0), m_x08(0), m_x10(0), m_x18(0), m_x20(0),
          m_bit(-1), m_x30(0), m_code(0), m_value(0) { }
};
#endif

#define LV1_ILLEGAL_PARAMETER   (-17)
#define LV1_BUSY                (-9)
#define LV1_WRONG_STATE         (-11)
#define LV1_NOT_IMPLEMENTED     (-20)
#define LV1_DENIED_BY_POLICY    (-4)
#define LV1_NO_MATCH            (-13)
#define LV1_ALIGNMENT_ERROR     (-23)
#define LV1_CONDITION_NOT_SATISFIED (-16)
#define LV1_UNSUPPORTED_PARAMETER (-15)

class lpm_hw;
class lpm_bookmarks;
class lpm;
struct hv_thread_lpm {
    char pad0[0x548];
    u64 out[8];
    char pad588[0x5d8 - 0x588];
    lpm_hw *m_lpm;
};
extern __thread hv_thread_lpm t_hv_thread;

class lpm_hw {
public:
    char pad0[0x20];
    u64 m_tp[2];
    char pad30[0x40 - 0x30];
    spin_lock *m_lock;
    char pad48[0x80 - 0x48];
    u32 m_control;
};

class lpm_regs {
public:
    spin_lock m_lock;
    u32 m_pad04;
    u64 m_mmio;
    u64 m_shadow64[4];
    u32 m_shadow[18];

    lpm_regs(u64 mmio);
    ~lpm_regs();

    void detach(spin_lock::lock *g);

    u32 read(spin_lock::lock *g, int reg);
    u64 read64(spin_lock::lock *g, int reg);

#ifdef LPM_HVCALLS
    u32 modify(spin_lock::lock *g, u64 reg, u32 value, u32 mask);
#else
    u32 modify(spin_lock::lock *g, int reg, u32 value, u32 mask);
#endif
    u64 write64(spin_lock::lock *g, int reg, u64 value);

    void reset();
};

enum lpm_reg {
    LPM_REG_GROUP_CONTROL   = 0,
    LPM_REG_DEBUG_BUS_CTL   = 1,
    LPM_REG_PM_STATUS       = 2,
    LPM_REG_PM_CONTROL      = 3,
    LPM_REG_PM_INTERVAL     = 4,
    LPM_REG_PM_COUNTER      = 5,
    LPM_REG_PM_START_STOP   = 9,
    LPM_REG_PM07_CONTROL    = 10
};

struct lpm_bookmark {
    u32 m_kind;
    u32 m_pad04;
    u64 m_id;
    u64 m_value;
    unsigned short m_mode;
};

class lpm_bookmarks;

extern char g_logical_ppe_class[];
extern char g_logical_spe_class[];

class lpm_trace_buffer {
public:
    char pad0[0xc];
    u32 m_mode;
    char pad10[0x40 - 0x10];
    u64 m_bytes;
    u64 m_size;
    char pad50[0x70 - 0x50];
    u64 m_handle;
};

struct lpm_trace_map {
    u64 m_a;
    u64 m_b;
    u64 m_c;
    u64 m_d;
    u64 m_e;
};

class memory_segment;
class lf_node;
class lpm;

#ifdef LPM_MONITOR_REF_DTOR
struct monitor_ref : weak_ref {
    ~monitor_ref()
    {
        if (owner != 0)
            owner->detach(this);
    }
};
struct lpm_segment_ref {
    memory_segment *m_ptr;
    memory_segment *operator->() const { return m_ptr; }
    inline void reset();
    inline ~lpm_segment_ref();
};
#define LPM_MONITOR_REF monitor_ref
#define LPM_SEGMENT_REF lpm_segment_ref
#else
#define LPM_MONITOR_REF weak_ref
#define LPM_SEGMENT_REF memory_segment *
#endif

class lpm_trace : public auto_release_object {
public:
    spin_lock m_lock;
    u32 m_closed;
    u32 m_users;
    u32 m_pad3c;
    LPM_SEGMENT_REF m_segment;
    lpm_trace_buffer *m_buffer;
    LPM_MONITOR_REF m_owner;
    lf_node *m_node;

    lpm_trace(u64 *status, lpm *o, struct lpm_trace_setup *s);
    virtual ~lpm_trace();
    virtual long do_copy_out(u64 offset, u64 size, u64 *copied);
    virtual u64 do_map(lpm_trace_map *req, u64 *out);
    virtual void closed() { }
    virtual void start_buffer();
    virtual void stop_buffer();

    long copy_out(u64 offset, u64 size, u64 *copied);

    u64 map(lpm_trace_map *req, u64 *out);

    void close();
    void on_event(void *source, int event);
};

#define LPM_MAP_TAG             0x23a6d9187050e600UL

template <class T> class lpm_ref {
public:
    T *m_ptr;

    lpm_ref() : m_ptr(0) { }
    ~lpm_ref()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
    lpm_ref &operator=(T *p)
    {
        if (p != 0)
            p->add_ref();
        T *old = m_ptr;
        m_ptr = p;
        if (old != 0)
            old->release();
        return *this;
    }
    operator T *() const { return m_ptr; }
    T *operator->() const { return m_ptr; }
    T *get() const { return m_ptr; }
};

class lpm_link {
public:
    lpm_link *m_next;
    lpm_link *m_prev;

    lpm_link() : m_next(this), m_prev(this) { }
    virtual ~lpm_link() { }

    lpm_link *following() const
    {
        lpm_link *n = m_next;
        return n != this ? n : 0;
    }
};

class lpm_bookmarks : public auto_release_object {
public:
    spin_lock m_lock;
    u32 m_pad34;
    LPM_MONITOR_REF m_owner;
    lpm_link m_head;
    lf_node *m_node;

    lpm_bookmarks(u64 *status, lpm *o);
    ~lpm_bookmarks();
    u64 attach();
    void on_event(void *source, int event);
    long shutdown();
    void *add_ppe(u64 *status, lpar_object *t, lpm_bookmark *req);
    void *add_spe(u64 *status, lpar_object *t, lpm_bookmark *req);
    long remove(u64 id);
};

class lpm_targets;

class lpm : public lpar_object {
public:
    spin_lock m_lock;
    u32 m_state;
    u32 m_traced;
    u32 m_node_id;
    u64 m_mmio_base;
    lpm_regs m_regs;
    u64 m_hid0;
    u32 m_control;
    u32 m_padf4;
    lpm_ref<lpm_targets> m_targets;
    lpm_ref<lpm_bookmarks> m_bookmarks;
    lpm_ref<lpm_trace> m_trace;
    lpm_link m_slots[61];
    lf_list m_hooks;

    lpm(u64 *status, lpar *owner, u32 node, u64 base);
    virtual ~lpm();
    void started();
    void stopped();

    void notify(int event);

    u64 add_slot(u64 group, class lpm_slot *s, lpm_signal_setting *cur);
};

bool lpm_platform_allows();

struct lpm_node_info {
    char pad0[8];
    u64 m_base;
};
lpm_node_info *lpm_node_info_of(u64 node);

struct lpm_holder {
    spin_lock m_lock;
    u32 m_pad04;
    lpm *m_lpm;
};
extern lpm_holder g_lpm_holder;
lpm *lpm_holder_get(lpm_holder *h);

struct lpm_trace_request {
    u32 m_node;
    u32 m_tb_type;
    u64 m_arg3;
    u64 m_tb_size;
    u64 m_tb_addr;
    u64 m_pad20;
    u64 m_pad28;
    bool m_b30;
    bool m_b31;
};
class lpm_trace_config;
lpm_trace_config *lpm_make_trace_config(lpm_trace_request *r, u64 mode);
lpm_trace *lpm_make_trace(u64 *status, lpm *o, lpm_trace_config *c);
u64 lpm_attach_trace(lpm *o, lpm_trace *t);

u64 lpm_signal_none(lpm *o);
u64 lpm_signal_set_ppe(lpm *o, u64 group, lpar_object *spe,
                       lpm_signal_setting *req,
                       lpm_signal_setting *cur);
u64 lpm_signal_set_spe(lpm *o, u64 group, lpar_object *spe,
                         lpm_signal_setting *req,
                         lpm_signal_setting *cur);
u64 lpm_signal_set(lpm *o, u64 group, lpm_signal_setting *req,
                   lpm_signal_setting *cur);

#define LPM_SIGNAL_TAG          0x2805ec8626314900UL
#define LPM_PRESENT_TAG         0x320c17768e399a00UL

void *sub_2BF33C(long cpu);

struct lpm_spe_view {
    char pad0[0x70];
    u64 **m_x70;
    lpm_hw *m_hw;
};

void spe_hang_stop(long node);

struct lpm_privileges {
    u32 m_count;
    u32 m_pad04;
    u64 m_mask;
    bool m_p0;
    bool m_p1;
    bool m_p2;
    bool m_p3;
    bool m_p4;
    bool m_p5;
    bool m_p6;
    bool m_p7;
    bool m_p8;
    bool m_p9;
    bool m_p10;
};

long lpm_get_privileges(u32 node_id, lpm_privileges *p);

#define LPM_HID0                1008
#define LPM_HID0_TRACE          0x0080000000000000UL

static inline u64 lpm_mfspr_hid0()
{
    u64 v;
    __asm__ volatile("mfspr %0,1008" : "=r"(v));
    return v;
}
static inline void lpm_mtspr_hid0(u64 v)
{
    __asm__ volatile("mtspr 1008,%0" : : "r"(v));
}
static inline u64 lv1_hid0_lpm_field(u64 v)
{
    return (v << 55) & LPM_HID0_TRACE;
}

extern char g_lpm_class[];

u64 lpm_check_running(lpm *o);
u64 lpm_check_stopped(lpm *o);
long lpm_detach(lpm *o, int all);
void lpm_release_node(int node_id);

#define LPM_NOT_PRESENT         0x320c17768e399a06UL

#define LPM_SPR_TRIGGER         1014
#define LPM_SPR_TRIGGER_MASK    0x0000000600000000UL

static inline u64 lpm_mfspr_trigger()
{
    u64 v;
    __asm__ volatile("mfspr %0,1014" : "=r"(v));
    return v;
}
static inline void lpm_mtspr_trigger(u64 v)
{
    __asm__ volatile("mtspr 1014,%0" : : "r"(v) : "memory");
}

#ifdef LPM_HVCALLS
static inline void *lpm_table_get(const linear_table_detail::table *t, u64 id)
{
    int found = id <= t->bucket_offset(t->count - 1) + t->bucket_extent(t->count - 1) - 1;
    if (__builtin_expect(found, 1)) {
        if (!__builtin_expect(t->is_available(id), 0))
            return t->at(id);
        found = 0;
    }
    return (void *)(long)found;
}

static inline lpar_object *find_class_object(u64 id, char *cls)
{
    lpar_object *o = (lpar_object *)lpm_table_get(&t_partition->m_objects, id);
    if (o == 0 || o->m_class != cls)
        return 0;
    return o;
}

static inline lpm *find_lpm(u64 id)
{
    lpar_object *o = (lpar_object *)lpm_table_get(&t_partition->m_objects, id);
    if (o == 0 || o->m_class != g_lpm_class)
        return 0;
    return (lpm *)o;
}

static inline lpar_object *find_class_object(const linear_table_detail::table *t,
                                             u64 id, char *cls)
{
    lpar_object *o = (lpar_object *)lpm_table_get(t, id);
    if (o == 0 || o->m_class != cls)
        return 0;
    return o;
}

static inline lpm *find_lpm(const linear_table_detail::table *t, u64 id)
{
    lpar_object *o = (lpar_object *)lpm_table_get(t, id);
    if (o == 0 || o->m_class != g_lpm_class)
        return 0;
    return (lpm *)o;
}
#else
static inline lpar_object *find_class_object(u64 id, char *cls)
{
    lpar_object *o = find_object(id);
    if (o == 0 || o->m_class != cls)
        return 0;
    return o;
}

static inline lpm *find_lpm(u64 id)
{
    lpar_object *o = find_object(id);
    if (o == 0 || o->m_class != g_lpm_class)
        return 0;
    return (lpm *)o;
}
#endif

void lpm_register_hvcalls();
u64 lv1_construct_lpm(u64 node_id, u64 tb_type, u64 arg3, u64 mode,
                      u64 tb_addr, u64 tb_size);
u64 lv1_set_lpm_interrupt_mask(u64 lpm_id, u64 mask, u64 mode);
u64 lv1_copy_lpm_trace_buffer(u64 lpm_id, u64 offset, u64 size);
u64 lv1_destruct_lpm(u64 lpm_id);
u64 lv1_set_lpm_spr_trigger(u64 lpm_id, u64 value);
u64 lv1_set_lpm_signal(u64 lpm_id, u64 group, u64 bus_select,
                       u64 signal_select, u64 attr1, u64 attr2,
                       u64 attr3);
u64 lv1_stop_lpm(u64 lpm_id);
u64 lv1_start_lpm(u64 lpm_id);
u64 lv1_set_lpm_counter(u64 lpm_id, u64 counter_01, u64 mask_01,
                        u64 counter_23, u64 mask_23);
u64 lv1_set_lpm_debug_bus_control(u64 lpm_id, u64 value, u64 mask);
u64 lv1_set_lpm_group_control(u64 lpm_id, u64 value, u64 mask);
u64 lv1_set_lpm_counter_control(u64 lpm_id, u64 counter, u64 value,
                                u64 mask);
u64 lv1_set_lpm_trigger_control(u64 lpm_id, u64 value, u64 mask);
u64 lv1_set_lpm_interval(u64 lpm_id, u64 value, u64 mask);
u64 lv1_set_lpm_general_control(u64 lpm_id, u64 control, u64 control_mask,
                                u64 alt_control, u64 alt_mask);
u64 lv1_get_lpm_interrupt_status(u64 lpm_id);
u64 lv1_delete_lpm_event_bookmark(u64 lpm_id, u64 kind, u64 id);
u64 lv1_add_lpm_event_bookmark(u64 lpm_id, u64 kind, u64 id, u64 value,
                               u64 mode);
u64 lv1_lpm_hcall_243(u64 lpm_id, u64 b, u64 c, u64 a, u64 e);

#endif
