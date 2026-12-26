#ifndef LV1_UX_TIMER_H
#define LV1_UX_TIMER_H

#include "ux_region_manager.h"

class Process;

u64 ps_to_ticks(u64 ps);
u64 ticks_to_ps(u64 ticks);

struct core_timer;
void core_timer_cancel(core_timer *t);
int core_timer_set(core_timer *t, u64 when, u64 *old);
#ifndef UX_TIMER_OWN_GLOBALS
extern core_timer g_ux_core_timer;
extern ux_list_node g_ux_timers;
#endif

class ux_timer : public ux_list_node {
public:
#ifdef UX_TIMER_OWN_GLOBALS
    __attribute__((used)) ux_timer();
    virtual __attribute__((used)) ~ux_timer();
#else
    ux_timer();
    virtual ~ux_timer();
#endif
    virtual u64 deadline();
    virtual bool arm();
    virtual void check();
    virtual void cancel();

    static void insert(ux_timer *t);
    static ux_timer *first();

    u64 m_deadline;
    u8 m_armed;
};

class alarm_timer : public ux_timer {
public:
    alarm_timer(Process *p);
    virtual ~alarm_timer();
    virtual void cancel();

    Process *m_process;
};

class wake_timer : public ux_timer {
public:
    wake_timer(Process *p);
    virtual ~wake_timer();
    virtual void check();
    virtual void cancel();

    Process *m_process;
};

class timeout_timer : public ux_timer {
public:
    timeout_timer(Process *p);
    virtual ~timeout_timer();
    virtual void check();
    virtual void cancel();

    Process *m_process;
};

void start_idle_timer();
void start_debug_timer();

#endif
