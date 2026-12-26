#include "ux_runtime.h"

long sys_sigreturn(u64 frame);
int sys_getpid();
int sys_getppid();
int sys_fork(u64 entry);
long sys_exit(int status);
int sys_exec(u64 path, u64 argv);
int sys_wait(u64 status);
int sys_open(u64 upath, int flags);
int sys_close(int fd);
long sys_read(int fd, u64 buf, u64 size);
long sys_write(int fd, u64 buf, u64 size);
long sys_lseek(int fd, u64 offset, int whence);
int sys_access(u64 upath);
long sys_sigaction(int sig, u64 act, u64 oact);
int sys_kill(int pid, int sig);
int sys_brk(u64 addr);
int sys_socket(int family, int type, int protocol);
int sys_bind(int fd, u64 addr, u32 len);
int sys_listen(int fd, int backlog);
int sys_accept(int fd, u64 addr, u64 len);
int sys_connect(int fd, u64 addr, u32 len);
int port10_receive();
int sys_pause(u64 mask);
u32 sys_alarm(u32 seconds);
long do_mmap(u64 addr, u64 len, int prot, int flags, int fd);
int do_munmap(u64 addr, u64 len);
int sys_stat(u64 upath);
int port10_send(int word);
int sys_munmap(u64 addr, u64 size);
int sys_mmap(u64 size, u64 addr);
int sys_select(int nfds, u64 r, u64 w, u64 e, u64 timeout);
long sys_getcwd(u64 buf, u64 size);
int sys_sync();
int sys_setpriority(int which, int prio);
int ux_mmap(u64 size, u64 addr, u64 anonymous);
int ux_munmap(u64 addr, u64 size);

long syscall_sigreturn(u64 frame)
{
    sys_sigreturn(frame);
    return 0;
}

long syscall_exit(long status)
{
    sys_exit(status);
    return 0;
}

long syscall_port10_send(long word)
{
    port10_send(word);
    return 0;
}

long syscall_getppid()
{
    return sys_getppid();
}

long syscall_getpid()
{
    return sys_getpid();
}

long syscall_pause(u64 mask)
{
    return sys_pause(mask);
}

long syscall_port10_receive()
{
    return port10_receive();
}

long syscall_wait(u64 status)
{
    return sys_wait(status);
}

long syscall_exec(u64 path, u64 argv)
{
    return sys_exec(path, argv);
}

long syscall_fork(u64 entry)
{
    return sys_fork(entry);
}

long syscall_accept(long fd, u64 addr, u64 len)
{
    return sys_accept(fd, addr, len);
}

long syscall_listen(long fd, long backlog)
{
    return sys_listen(fd, backlog);
}

long syscall_bind(long fd, u64 addr, u64 len)
{
    return sys_bind(fd, addr, len);
}

long syscall_socket(long family, long type, long protocol)
{
    return sys_socket(family, type, protocol);
}

long syscall_kill(long pid, long sig)
{
    return sys_kill(pid, sig);
}

long syscall_close(long fd)
{
    return sys_close(fd);
}

long syscall_ux_mmap(u64 size, u64 addr, u64 anonymous)
{
    return ux_mmap(size, addr, anonymous);
}

long syscall_setpriority(long which, long prio)
{
    return sys_setpriority(which, prio);
}

long syscall_sync()
{
    return sys_sync();
}

long syscall_getcwd(u64 buf, u64 size)
{
    return sys_getcwd(buf, size);
}

long syscall_munmap(u64 addr, u64 len)
{
    return do_munmap(addr, len);
}

long syscall_sigaction(long sig, u64 act, u64 oact)
{
    return sys_sigaction(sig, act, oact);
}

long syscall_brk(u64 addr)
{
    return sys_brk(addr);
}

long syscall_read(long fd, u64 buf, u64 size)
{
    return sys_read(fd, buf, size);
}

long syscall_ux_munmap(u64 addr, u64 size)
{
    return ux_munmap(addr, size);
}

long syscall_munmap_region(u64 addr, u64 size)
{
    return sys_munmap(addr, size);
}

long syscall_mmap(u64 addr, u64 len, long prot, long flags, long fd)
{
    return do_mmap(addr, len, prot, flags, fd);
}

long syscall_lseek(long fd, u64 offset, long whence)
{
    return sys_lseek(fd, offset, whence);
}

long syscall_write(long fd, u64 buf, u64 size)
{
    return sys_write(fd, buf, size);
}

long syscall_stat(u64 upath)
{
    return sys_stat(upath);
}

long syscall_access(u64 upath)
{
    return sys_access(upath);
}

long syscall_open(u64 upath, long flags)
{
    return sys_open(upath, flags);
}

long syscall_select(long nfds, u64 r, u64 w, u64 e, u64 timeout)
{
    return sys_select(nfds, r, w, e, timeout);
}

u64 syscall_alarm(u64 seconds)
{
    return sys_alarm(seconds);
}

long syscall_mmap_region(u64 size, u64 addr)
{
    return sys_mmap(size, addr);
}

long syscall_connect(long fd, u64 addr, u64 len)
{
    return sys_connect(fd, addr, len);
}

struct syscall_table {
    void *m_entries[37];

    syscall_table()
    {
        m_entries[0] = (void *)syscall_sigreturn;
        m_entries[1] = (void *)syscall_getpid;
        m_entries[2] = (void *)syscall_getppid;
        m_entries[3] = (void *)syscall_fork;
        m_entries[4] = (void *)syscall_exit;
        m_entries[5] = (void *)syscall_exec;
        m_entries[6] = (void *)syscall_wait;
        m_entries[7] = (void *)syscall_open;
        m_entries[8] = (void *)syscall_close;
        m_entries[9] = (void *)syscall_read;
        m_entries[10] = (void *)syscall_write;
        m_entries[11] = (void *)syscall_lseek;
        m_entries[12] = (void *)syscall_access;
        m_entries[13] = (void *)syscall_sigaction;
        m_entries[14] = (void *)syscall_kill;
        m_entries[15] = (void *)syscall_brk;
        m_entries[16] = (void *)syscall_socket;
        m_entries[17] = (void *)syscall_bind;
        m_entries[18] = (void *)syscall_listen;
        m_entries[19] = (void *)syscall_accept;
        m_entries[20] = (void *)syscall_connect;
        m_entries[21] = (void *)syscall_port10_receive;
        m_entries[22] = (void *)syscall_pause;
        m_entries[23] = (void *)syscall_alarm;
        m_entries[24] = (void *)syscall_mmap;
        m_entries[25] = (void *)syscall_munmap;
        m_entries[26] = (void *)syscall_stat;
        m_entries[27] = (void *)syscall_port10_send;
        m_entries[28] = (void *)syscall_munmap_region;
        m_entries[29] = (void *)syscall_mmap_region;
        m_entries[30] = (void *)syscall_select;
        m_entries[31] = (void *)syscall_getcwd;
        m_entries[33] = (void *)syscall_sync;
        m_entries[34] = (void *)syscall_setpriority;
        m_entries[35] = (void *)syscall_ux_mmap;
        m_entries[36] = (void *)syscall_ux_munmap;
    }
};
syscall_table g_syscall_table;
