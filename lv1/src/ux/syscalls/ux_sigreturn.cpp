#include "ux_fs.h"

void sys_sigreturn()
{
    current_pthread()->sigreturn();
}
