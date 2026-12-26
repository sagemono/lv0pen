#include "console_devices.h"

char *g_console_buffer;

class buffer_console_port : public console_port {
public:
    buffer_console_port(u64 index, u64 unused, int bus);
};

buffer_console_port::buffer_console_port(u64 index, u64 unused, int bus) : console_port(index)
{
    g_console_buffer = (char *)std::malloc(4096);
    buffer_device *d = new (std::nothrow) buffer_device(this, 4096, g_console_buffer);
    if (d == 0) {
        m_device = 0;
        return;
    }
    m_device = d;
    if (d->init() == 0)
        m_open = true;
}

int console_port18_init(int bus)
{
    if (g_hypervisor_console_request != 23)
        return 0;
    new (std::nothrow) buffer_console_port(18, 0, bus);
    copy_console_port(18, 0);
    g_hypervisor_console_request = 18;
    g_hypervisor_console = 18;
    return 1;
}
