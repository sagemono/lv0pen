#include "ux_timer.h"

void set_debug_interface(int on);

class debug_timer : public ux_timer {
public:
    debug_timer() { m_deadline = ~0UL; }
    virtual ~debug_timer() { }
    virtual void cancel();
    virtual void check();
    virtual bool arm();
};

void debug_timer::cancel()
{
    m_armed = 0;
}

void debug_timer::check()
{
    set_debug_interface(0);
    ux_timer::check();
}

bool debug_timer::arm()
{
    set_debug_interface(1);
    return ux_timer::arm();
}

debug_timer g_debug_timer;

void start_debug_timer()
{
    ux_timer::insert(&g_debug_timer);
}
