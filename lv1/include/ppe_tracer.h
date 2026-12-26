#ifndef LV1_PPE_TRACER_H
#define LV1_PPE_TRACER_H

#include "ref.h"
#include "spin_lock.h"
#include "io_irq.h"
#include "cellos_std.h"
#include "memory_segment.h"

typedef unsigned char u8;

struct tracer_config {
    class lpar *lpar;
    u64 context;
    char *regs;
    u64 size;
    u64 buffer;
    u64 tag;
    u64 counters;
    u8 sample_regs;
    u8 any_state;
    u8 stop_when_full;
    u8 with_status;

#ifdef PPE_TRACER_UNIT
    tracer_config *set_flags(u64 flags);
#else
    void set_flags(u64 flags);
#endif
};

class tracer_buffer : public auto_release_object {
public:
    spin_lock m_lock;
    tracer_config m_config;
    u64 m_page;
    u64 m_offset;
    u64 m_count;
    u64 m_record_size;
    u64 m_counter_bits;
    u64 m_counter_count;
    u64 m_start;
    u64 m_page_size;
    memory_segment *m_segment;
    u64 m_overflow;

    tracer_buffer(u64 *status, tracer_config *c);
    virtual ~tracer_buffer();

    bool record(u64 *frame);
    bool sample(u64 *frame);
    void release_segment();
};

class event_callback {
public:
    virtual ~event_callback() { }
    virtual void invoke(void *source, int event) = 0;
};
typedef callback_node<event_callback> event_callback_node;

template <class T> class member_event_callback : public event_callback {
public:
    T *m_obj;
    void (T::*m_fn)(void *source, int event);

    member_event_callback(T *obj, void (T::*fn)(void *, int)) : m_obj(obj), m_fn(fn) { }
    void invoke(void *source, int event) { (m_obj->*m_fn)(source, event); }
};

struct tracer_owner {
    char pad0[4];
    u32 cpu;
};
class periodic_tracer {
public:
    spin_lock m_lock;
    int m_state;
    tracer_owner *m_owner;
    u64 m_period;
    u64 m_min_period;
    u64 m_default_period;
    u64 *m_timer;
    weak_ref m_target;
    tracer_buffer *m_buffers[2];
    u64 m_running;
    u64 m_pending;
    event_callback_node *m_node;

    periodic_tracer(tracer_owner *owner);
    u64 watch_target();
    u64 set_frequency(u64 period);
    u64 set_target(auto_release_object *t);
    u64 stop(spin_lock::lock &held, unsigned int cpu, u64 *count, u64 *overflow);
    void stop_all();
    void on_event(void *source, int event);
    u64 start(unsigned int cpu, tracer_config *c);
};
extern periodic_tracer *g_periodic_tracer;
extern periodic_tracer *g_running_tracer;

#endif
