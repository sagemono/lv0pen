#ifndef LV1_ISOLATED_SPE_H
#define LV1_ISOLATED_SPE_H

#include "logical_spe.h"

int spu_is_running(unsigned long spu_id, bool *running);
int spu_run(unsigned long spu_id);
int spu_load_lv1ldr(unsigned long spu_id, const void *params);
int spu_load_isoldr(unsigned long spu_id, long a0, long a1, long a2, long a3, long a4,
                    long a5, long a6);
int spu_load_lv2ldr(unsigned long spu_id, long a0, long a1, long a2);
int spu_load_appldr(unsigned long spu_id, long a0, long a1);
int spu_is_stopped(unsigned long spu_id, bool *stopped);
int spu_handle_class2_interrupt(unsigned long spu_id, u64 status, u64 *clear,
                                u64 *a, u64 *b);
int spu_handle_class0_interrupt(unsigned long spu_id, u64 status, u64 *clear,
                                u64 *a, u64 *b);
int spu_exit_isolation(unsigned long spu_id);

u64 get_lpar_auth_id(u64 lpar, u64 *auth_id);
u64 check_iso_enabled(u64 lpar, u64 mask);

static inline unsigned long spu_id_of(spe_hw *hw)
{
    return *(unsigned long *)hw;
}

void spe_exit_isolation(spe_hw *hw);

class iso_shadow : public spe_shadow {
public:
    iso_shadow(u64 page);
    void set_error(int rc);
    void restore();
    void stopped(int how);
};

typedef void (*iso_clear_fn)(u64 bits, void *arg);
class iso_class_source : public spe_irq_source {
public:
    int m_direct;
    u64 m_status;
    iso_clear_fn m_on_clear;
    void *m_arg;

    iso_class_source(spe_shadow *s, int cls, int direct, iso_clear_fn fn, void *arg);
    ~iso_class_source() { }

    iso_shadow *shadow() { return (iso_shadow *)m_shadow; }

    u64 peek();
    u64 status();
    u64 raised();
    void stop();
    void start();
    void rearm();
    int set_mask(u64 mask);
    void clear(u64 bits);
};

struct iso_node {
    void *m_owner;
    iso_node *m_prev;
    iso_node *m_next;

    void init(void *owner);
};

struct iso_queue {
    iso_node m_head;
    iso_node m_tail;

#ifdef POST_SPU_INIT
    iso_queue();
#endif

    void append(iso_node *n);
    iso_node *pop_front();
    iso_node *front();
    u64 remove(iso_node *n);
};

struct iso_slot {
    physical_spe *m_spe;
    u64 m_holder;

    void release(physical_spe *p);
    bool try_acquire(physical_spe *p);
};
extern iso_slot *g_iso_slot;

struct iso_scheduler {
    volatile u32 m_lock;
    iso_queue m_queues[2];
    u64 m_active;
    physical_spe *m_spe;
    u32 m_busy;

    u64 dequeue(iso_node *n, int queue);
    u64 enqueue(iso_node *n, int queue);

#ifdef POST_SPU_INIT
    iso_scheduler() __attribute__((used))
        : m_lock(0), m_active(0), m_spe(0), m_busy(0)
    {
    }
    void set_spe(physical_spe *spe);
#endif
};
extern iso_scheduler *g_iso_scheduler;
void iso_schedule(int done);

struct spe_pool {
    volatile u32 m_lock;
    logical_spe *m_owners[8];
    physical_spe *m_spes[8];
    int m_kinds[8];
    u64 m_count;

    u64 reserve(logical_spe *s, u64 index, u64 lpar_id);
    u64 release(u64 index);

#ifdef POST_SPU_INIT
    spe_pool() __attribute__((used))
        : m_lock(0), m_owners(), m_spes(), m_kinds(), m_count(0)
    {
    }
    void add(physical_spe *spe, int kind);
#endif
};
#ifdef LOGICAL_SPE_UNIT
extern spe_pool *g_spe_pool;
#else
extern spe_pool **g_spe_pool;
#endif

struct iso_params {
    int type;
    u64 queue;
    u64 args[7];
};

class isolated_spe : public logical_spe {
public:
    char m_shadow_area[sizeof(spe_shadow)];
    spe_ls_segment *m_ls;
    spe_shadow_segment *m_shadow_seg;
    iso_params m_params;
    iso_node m_node;
    u64 m_pending;
    u64 m_stop_status;
    void *m_timer;
    char m_timer_area[0x28];
    u64 m_timeout;

    isolated_spe(lpar *l, auto_release_object *parent, int kind, u64 *status);
    ~isolated_spe();

    static isolated_spe *of(void *p)
    {
        isolated_spe *s = (isolated_spe *)p;
        if (s == 0 || s->m_initial_state != 0x2000000000000UL)
            return 0;
        return s;
    }
    iso_shadow *shadow() { return (iso_shadow *)m_shadow; }

    u64 set_timeout(u64 ticks, u64, u64, spe_lock_guard *g);
    u64 load(u64 params, u64, u64, spe_lock_guard *g);
    void stopping(spe_lock_guard *g, int event);
    void interrupt(u64 cls);
    u64 start(physical_spe *p);
    u64 stop(u64, u64, u64, spe_lock_guard *g);
};

struct iso_spe_args {
    u64 a0;
    u64 auth_id;
    u64 a[5];
};

class iso_spe : public raw_spe {
public:
    char m_shadow_area[sizeof(spe_shadow)];
    spe_ls_segment *m_ls;
    spe_shadow_segment *m_shadow_seg;
    iso_spe_args m_args;

    iso_spe(lpar *l, auto_release_object *parent, int kind, u64 *status);
    ~iso_spe() { }

    static iso_spe *of(logical_spe *s)
    {
        if (s == 0 || s->m_initial_state != 0x3000000000000UL)
            return 0;
        return static_cast<iso_spe *>(s);
    }
    iso_shadow *shadow() { return (iso_shadow *)m_shadow; }

    void interrupt(u64 cls);
    u64 resume(u64, u64, u64, spe_lock_guard *g);
    void stopping(spe_lock_guard *g, int event);
    u64 stop(u64, u64, u64, spe_lock_guard *g);
    void started();
    u64 start(u64 args, u64 index, u64, spe_lock_guard *g);
};

u64 iso_spe_create(lpar *l, auto_release_object *parent, int kind, u64 *id,
                   u64 *ls, u64 *priv2, u64 *ps, u64 *shadow);

u64 construct_logical_spe(u64 shift0, u64 shift1, u64 shift2, u64 shift3, u64 shift4,
                          u64 region_id, u64 kind, u64 *ls, u64 *priv2, u64 *ps,
                          u64 *unused, u64 *shadow, u64 *id);
u64 spe_slb_op(u64 id, u64 op, u64 index, u64 esid, u64 vsid);
u64 kernel_spe_set_timer(u64 id, u64 ticks);
u64 kernel_spe_destroy(u64 id);
u64 kernel_spe_start_with(u64 id, iso_params a);

u64 isolated_spe_create(lpar *l, auto_release_object *parent, int kind, u64 *id,
                        u64 *ls, u64 *priv2, u64 *ps, u64 *shadow);

#endif
