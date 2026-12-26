#include "ux_timer.h"
#include "ux_pthread.h"

u64 core_time();
u8 core_stop_requested(int what);

class idle_timer : public ux_timer {
public:
    virtual ~idle_timer() { }
    virtual void check();
    virtual void cancel();
};

idle_timer g_idle_timer;

void idle_timer::check()
{
}

inline __attribute__((used)) void start_idle_timer()
{
    idle_timer *t = &g_idle_timer;
    if (t->m_deadline != 0)
        return;
    t->m_deadline = get_timebase() + ps_to_ticks(10000000000UL);
    ux_timer::insert(t);
}

void idle_timer::cancel()
{
    ux_timer::cancel();
    PThread *t = static_cast<PThread *>(last_thread());
    if (t != 0 && t->set_flags(0) == g_user_thread_slot) {
        u64 ran = core_time() - t->m_run_start;
        if (ran > ps_to_ticks(10000000000UL)) {
            t->m_run_start = 0;
            scheduler_requeue(t);
        }
    }
    if (!core_stop_requested(10))
        return;
    start_idle_timer();
}
