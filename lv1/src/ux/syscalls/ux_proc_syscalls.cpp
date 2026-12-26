#include "ux_fs.h"

int ux_munmap(u64 addr, u64 size);
int ux_mmap(u64 size, u64 *addr, int anonymous);

int sys_munmap(u64 addr, u64 size)
{
    return ux_munmap(addr, size);
}

int sys_mmap(u64 size, u64 *addr)
{
    return ux_mmap(size, addr, 1);
}

int sys_getpid()
{
    return current_pthread()->m_process->m_pid;
}

int sys_getppid()
{
    Process *parent = current_pthread()->m_process->m_parent;
    if (parent != 0)
        return parent->m_pid;
    return 0;
}
