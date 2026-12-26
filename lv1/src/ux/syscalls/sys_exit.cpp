#include "ux_fs.h"

void sys_exit(int code)
{
    current_pthread()->m_process->terminate(code);
}
