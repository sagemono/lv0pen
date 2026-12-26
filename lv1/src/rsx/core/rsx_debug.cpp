#include "rsx_driver.h"
#include "loader_param.h"
#include "ref.h"
#include "cpu.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

long time_usec();

class rsx_debug_state {
public:
    auto_release_object *m_object;
    u32 m_count;
    u64 m_period;
    u64 m_next;
    u64 m_20;

    rsx_debug_state() : m_object(0)
    {
        swap_pointer(&m_object, (auto_release_object *)0);
        m_count = 0;
        m_period = 1000000;
        m_next = rsx_time_base() + 1000000;
        m_20 = 0;
    }
    ~rsx_debug_state()
    {
        if (m_object)
            m_object->release();
    }
};
rsx_debug_state *g_rsx_debug_state;
u64 g_rsx_debug_param;

void rsx_debug_destroy()
{
    rsx_debug_state *s = g_rsx_debug_state;
    if (s) {
        delete s;
        g_rsx_debug_state = 0;
    }
}

int rsx_debug_create()
{
    loader_param_get(loader_params(), "sys.lv1.rsxdebug", &g_rsx_debug_param);
    rsx_debug_state *s = new (std::nothrow) rsx_debug_state;
    if (s == 0)
        return -2;
    g_rsx_debug_state = s;
    return 0;
}

void rsx_delay_usec(u32 us)
{
    long end = time_usec() + us;
    while (end > time_usec())
        ;
}
