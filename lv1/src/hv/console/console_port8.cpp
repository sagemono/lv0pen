#define CONSOLE_PORT8_UNIT
#include "console_devices.h"

int console_port8_init(int arg)
{
    if (g_hypervisor_console_request != 23)
        return 0;
    console_port *p = new (std::nothrow) console_port(8, 0, arg);
    if (p != 0) {
        port8_device *d = new (std::nothrow) port8_device(p, arg);
        if (d != 0) {
            p->m_device = d;
            if (d->init() == 0)
                p->m_open = true;
        } else {
            p->m_device = 0;
        }
    }
    copy_console_port(8, 0);
    g_hypervisor_console_request = 8;
    g_hypervisor_console = 8;
    return 1;
}
