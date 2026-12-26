#define CONSOLE_DEVICE_IMPL
#include "console_devices.h"
#include "console.h"

int port8_device::v7()
{
    return 0;
}

int port8_device::receive(void *buf, u64 size, u16 *len)
{
    *len = 0;
    return 0;
}

int port8_device::init()
{
    return 0;
}

int port8_device::v5()
{
    return 0;
}

int port8_device::v6()
{
    return 0;
}

int port8_device::send(const void *buf, u64 len, u16 *status)
{
    u32 n = len - 16;
    *status = 16;
    serial_write((const char *)buf + 16, (u16)n);
    *status = n + *status;
    return 0;
}

port8_device::~port8_device()
{
}

port8_device::port8_device(console_port *p, int arg)
    : console_device(p, 0, arg)
{
}
