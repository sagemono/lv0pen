#include "ux_fs.h"

extern u8 g_signal_default[193];

int sys_signal(int sig, u64 handler, u64 uhandler)
{
    if (sig <= 0 || sig > 192)
        return -11;
    if (handler != 0 && (sig == 9 || sig == 19))
        return -11;
    PThread *t = current_pthread();
    Process *p = t->m_process;
    u64 probe;
    if (p->copy_user(uhandler, (char *)&probe, 8, 8, 0, 0) != 0)
        return -256;
    u64 h = handler;
    if (t->signal_pending(sig)
        && (handler == 1 || (handler == 0 && g_signal_default[sig] == 2)))
        t->clear_signal(sig);
    p->swap_handler(sig, &h);
    if (p->copy_user(uhandler, (char *)&h, 8, 8, 1, 0) != 0)
        return -256;
    return 0;
}

int sys_pause()
{
    current_pthread()->sleep(0, 1);
    return -13;
}

void init_signal_defaults()
{
    for (int i = 40; i <= 192; i++)
        g_signal_default[i] = 2;
}
