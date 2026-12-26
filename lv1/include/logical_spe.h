#ifndef LV1_LOGICAL_SPE_H
#define LV1_LOGICAL_SPE_H

#include "outlet_listener.h"
#include "lpar.h"
#include "spe_hw.h"

typedef unsigned char u8;
typedef unsigned short u16;

class lpar_context;
class lpar_event {
public:
    virtual ~lpar_event() { }
    virtual void invoke(lpar_context *c, int event) = 0;
};
class lpar_event_function : public lpar_event {
public:
    void (*m_fn)(lpar_context *c, int event);

    lpar_event_function(void (*fn)(lpar_context *, int)) : m_fn(fn) { }
    void invoke(lpar_context *c, int event) { m_fn(c, event); }
};
typedef callback_node<lpar_event> lpar_event_node;

class lpar_context {
public:
    char pad0[0x38];
    lpar *m_lpar;
    char pad40[0x70 - 0x40];
    lf_list m_events;
};
extern __thread lpar_context *t_lpar_context;

struct spe_lock_guard {
    volatile u32 *m_lock;
    bool m_held;
    u64 m_msr;
};

struct spe_slb {
    u64 esid;
    u64 vsid;
};
struct spe_shadow {
    spe_hw *m_hw;
    u64 m_page;
    u64 m_sr1;
    u64 m_class0_mask;
    u64 m_tlb_index_hint;
    u64 m_resource_id;
    u64 m_fir;
    spe_slb m_slb[8];

    spe_shadow(u64 page);
    void clear_page();
    void update_page(u64 cls, u64 status);
    void restore();
};

class spe_irq_source : public outlet_listener {
public:
    spe_shadow *m_shadow;
    u64 m_class;
    bool m_pending;
    u64 m_mask;

    spe_irq_source(spe_shadow *s, u64 cls);
    ~spe_irq_source() { }
    virtual void rearm() = 0;
    virtual u64 status() = 0;
    virtual u64 peek() = 0;
    virtual void clear(u64 bits) = 0;
    virtual int set_mask(u64 mask) = 0;
    virtual u64 raised() = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
};
class spe_class_source : public spe_irq_source {
public:
    spe_class_source(spe_shadow *s, u64 cls);
    ~spe_class_source() { }

    void rearm();
    u64 status();
    u64 peek();
    void clear(u64 bits);
    int set_mask(u64 mask);
    u64 raised();
    void start();
    void stop();
};

class spe_irq_outlet : public io_irq_outlet {
public:
    spe_irq_source *m_source;

    spe_irq_outlet(u64 *status, lpar *l, spe_irq_source *src);
    ~spe_irq_outlet();
};

class logical_spe;
typedef u64 (logical_spe::*spe_method)(u64 a, u64 b, u64 c, spe_lock_guard *g);

class spe_event {
public:
    virtual void v0();
    virtual void v1();
    virtual void invoke(logical_spe *s, int event);
};
typedef callback_node<spe_event> spe_event_node;

class spe_switch_event {
public:
    virtual void v0();
    virtual void v1();
    virtual void invoke(logical_spe *s, spe_hw *hw, int event);
};
typedef callback_node<spe_switch_event> spe_switch_node;

class logical_spe : public lpar_object {
public:
    lf_list m_watchers;
    lf_list m_watchers2;
    physical_spe *m_spe;
    spe_shadow *m_shadow;
    spe_irq_outlet *m_outlets[3];
    io_irq_outlet *m_outlet;
    u64 m_outlet_mask;
    u64 m_outlet_allowed;
    u32 m_failed;
    auto_release_object *m_parent;
    volatile u64 m_state;
    u64 m_initial_state;
    lpar_context *m_context;
    lpar_event_node *m_node;
    volatile u32 m_lock;

    logical_spe(u64 *status, lpar *l, auto_release_object *parent,
                u64 initial, u64 state);
    virtual ~logical_spe();
    virtual void interrupt(u64 cls);
    virtual void stopping(spe_lock_guard *g, int event);

    void raise(u64 why);
    u64 call_locked(spe_method m, u64 a, u64 b, u64 c);
    void shutdown();
    u64 set_priv1(u64 reg, u64 value, u64, spe_lock_guard *);
    u64 write_problem_state(u64 off, u64 v, u64, spe_lock_guard *);
    u64 read_priv2(u64 reg, u64 v, u64, spe_lock_guard *);
    u64 write_priv2(u64 reg, u64 v, u64, spe_lock_guard *);
    u64 slb_op(u64 op, u64 index, u64 v, spe_lock_guard *);
    u64 set_interrupt_mask(u64 cls, u64 mask, u64, spe_lock_guard *);
    u64 clear_interrupt(u64 cls, u64 bits, u64 stat, spe_lock_guard *);
    u64 interrupt_status(u64 c0, u64 c1, u64 c2, spe_lock_guard *);
    u64 class_status(u64 cls, u64 v, u64, spe_lock_guard *);
    u64 set_outlet(u64 o, u64 mask, u64, spe_lock_guard *);
    u64 outlet_id(u64 cls, u64 id, u64, spe_lock_guard *);
    u64 invalidate_tlb(u64, u64, u64, spe_lock_guard *);
    u64 read_problem_state(u64 off, u64 v, u64, spe_lock_guard *);
    void release_spe();
    u64 destroy(u64 a, u64 b, u64 c, spe_lock_guard *g);

    void set_state(u64 state, u64 code);
    void unlock(spe_lock_guard *g);
    void lock(spe_lock_guard *g);
};

class raw_spe : public logical_spe {
public:
    u64 m_index;

    raw_spe(lpar *l, auto_release_object *parent, u64 initial, u64 state, u64 *status);
    ~raw_spe() { }

    u64 release_physical();
    u64 bind(u64 index);
};

class spe_ls_segment;
class spe_shadow_segment;

u64 managed_spe_create(lpar *l, auto_release_object *parent, int kind, u64 *id,
                       u64 *ls, u64 *priv2, u64 *ps, u64 *shadow);

extern const u64 g_spe_class_masks[3];

void suspend_partition_spes(lpar *p);

#endif
