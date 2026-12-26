#ifndef LV1_UX_SPU_THREAD_H
#define LV1_UX_SPU_THREAD_H

#include "ux_fs.h"
#include "ux_resource.h"
#include "pmpi.h"
#include "ux_event_handler.h"

class spu_class1_handler : public ux_irq_thread {
public:
    spu_class1_handler(u64 spu);
    virtual ~spu_class1_handler();
    virtual void handle();
    void reset();

    u64 m_spu;
    u64 m_outlet;
};

class spu_class2_handler : public ux_irq_thread {
public:
    spu_class2_handler(u64 spu);
    virtual ~spu_class2_handler();
    virtual void handle();
    void reset();
    void unmask(u64 bits);

    u64 m_spu;
    u64 m_outlet;
    u64 m_mask;
};

class spu_timer_handler : public ux_event_handler {
public:
    spu_timer_handler(u64 spu, u64 seconds);
    virtual ~spu_timer_handler();
    virtual void handle();

    u64 m_spu;
};

class spu_context : public ux_resource {
public:
    spu_context(u64 spu, u64 a0, u64 a1, u64 a2, u64 a3, u64 ls);
    virtual ~spu_context();

    u64 mailbox();
    void set_timer(spu_timer_handler *t);
    void prepare();
    void enable_mailbox();

    u64 m_spu;
    u64 m_args[4];
    u64 m_ls;
    u64 m_ls_mapped;
    u64 m_mailbox;
    spu_class1_handler *m_class1;
    spu_class2_handler *m_class2;
    spu_timer_handler *m_timer;
};

int core_spu_load_slb(u64 spu, u64 op, u64 index, u64 esid, u64 vsid);
int core_spu_set_timer(u64 spu, u64 ticks);
int core_spu_destroy(u64 spu);
int core_spu_start(u64 spu, u64 entry);
int core_spu_start_isolated(u64 spu, u64 a0, u64 a1, u64 a2, u64 a3, u64 a4,
                            u64 a5, u64 a6);
int core_spu_start_args(u64 spu, u64 a0, u64 a1, u64 a2);
int core_spu_create(u64 region, u64 page_shift, u64 *spu, u64 *ls, u64 *priv2, u64 *ps,
                    u64 *unused, u64 *shadow);
int core_irq_connect(u64 thread_bit, u64 outlet);

#endif
