#include "ux_fs.h"

#define WAIT_FILE "../src/UX/SystemCalls/wait.cc"

int sys_wait(u64 status)
{
    PThread *t = current_pthread();
    Process *p = t->m_process;
    int code;
    if (status != 0 && p->copy_user(status, (char *)&code, 4, 4, 0, 0) != 0)
        return -256;
    long children = 0;
    Process *child = p->find_exited_child(&children);
    if (children == 0)
        return -22;
    if (child == 0) {
        int rc = t->sleep(0, 1);
        if (rc != 0) {
            if (rc != 2)
                UX_ERROR(WAIT_FILE, 67, "failed Process::sleep() (%d)\n", rc);
            return -13;
        }
        child = p->find_exited_child(&children);
    }
    child->remove();
    g_dead_threads.send((u64)child->m_thread);
    if (status != 0) {
        code = child->m_exit_code;
        p->copy_user(status, (char *)&code, 4, 4, 1, 0);
    }
    return child->m_pid;
}
