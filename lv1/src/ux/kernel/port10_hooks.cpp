#include "ux_runtime.h"

typedef void (*core_hook)(int c);
core_hook set_idle_hook(core_hook h);
core_hook set_second_hook(core_hook h);

int port10_receive();
int port10_send(long word);

int port10_hooks_init()
{
    set_idle_hook((core_hook)port10_send);
    set_second_hook((core_hook)port10_receive);
    return 0;
}
