#define SIGNAL_ALL_PID
#include "ux_process.h"

int sys_kill(int pid, int sig)
{
    int rc = -11;
    if (sig <= 0)
        return rc;
    if (sig > 192)
        return rc;
    Process *p = Process::get(pid);
    rc = -17;
    if (p == 0)
        return rc;
    if (pid == 0)
        return rc;
    if (pid < -1)
        return rc;
    if (pid == -1)
        Process::signal_all(sig, pid);
    else
        p->signal(sig);
    return 0;
}
