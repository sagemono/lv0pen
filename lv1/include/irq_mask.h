#ifndef LV1_IRQ_MASK_H
#define LV1_IRQ_MASK_H

#include "cellos_core.h"

class irq_mask {
public:
    irq_mask() __attribute__((used));
    void set_levels(const int *level);
    int group_of(int irq);
    void raise(int irq);
    void lower(int irq);
    int pending();
    int set_level(int level);
    u64 set_enabled(u64 bits, u64 value);

    u64 m_effective;
    int m_level;
    u64 m_enabled;
    u64 m_level_mask;
    u64 m_prio_mask;
    u64 m_active;
    u64 m_active_prio;
    u64 m_by_prio[64];
    u64 m_by_level[32];
    u8 m_prio[64];
    signed char m_group[64];
    signed char m_order[64];
};

class HandlerThread;
class ThreadHandler {
public:
    ThreadHandler(short irq, u64 arg);
    u32 attach(HandlerThread *t);

    char m_body[48];
};
class HandlerThread {
public:
    HandlerThread();
    u32 configure(const ThreadConfig *cfg);

    char m_body[976];
};

class decrementer {
public:
    decrementer() __attribute__((used));
    void start();
    u64 read_tb();
    void disarm();
    void arm(u64 deadline);
    void expire();

    u64 m_deadline;
    u64 m_armed;
    ThreadHandler m_handler;
    HandlerThread m_thread;
    char m_stack[4096];
};

extern irq_mask *g_irq_mask;
extern decrementer *g_decrementer;

class lv0_interrupts {
public:
    lv0_interrupts() __attribute__((used));

    irq_mask m_mask;
    decrementer m_decrementer;
};

#endif
