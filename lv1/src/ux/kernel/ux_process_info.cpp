#include "ux_fs.h"

struct ux_loader_view {
    fs_node *m_file;
};

u64 ux_process_info(u64, u64 *cmd, u64 *arg, u64 *a0, u64 *a1, u64 *a2, u64 *a3, u64 *a4)
{
    switch (*cmd) {
    case 1: {
        Process *self = current_pthread()->m_process;
        Process *p = Process::get(*arg);
        if (p == 0)
            return -11;
        const char *name = ((ux_loader_view *)p->m_loader)->m_file->m_name;
        u64 len = ux_strlen(name) + 1;
        if (self->copy_user(*a0, (char *)name, len, 1, 1, 0) != 0)
            return -256;
        return 0;
    }
    case 0: {
        *arg = 0;
        *a0 = 0;
        for (int pid = 0; pid < UX_MAX_PROCESSES; pid++) {
            if (Process::get(pid) != 0) {
                *a0 |= 1ul << pid;
                ++*arg;
            }
        }
        return 0;
    }
    case 2: {
        Process *p = Process::get(*arg);
        if (p == 0)
            return -11;
        u64 *slots[5] = { a0, a1, a2, a3, a4 };
        for (int i = 0; i < 5; i++) {
            u64 *s = slots[i];
            int index = ((int *)s)[1];
            if (index >= 0) {
                long v = 0;
                if (p->m_stats != 0)
                    v = ((int *)p->m_stats)[index];
                *s = v;
            }
        }
        return 0;
    }
    case 3: {
        Process *p = Process::get(*arg);
        if (p == 0)
            return -11;
        u64 *slots[5] = { a0, a1, a2, a3, a4 };
        for (int i = 0; i < 5; i++) {
            int index = ((int *)slots[i])[1];
            if ((unsigned)(index - 3) <= 1 && p->m_stats != 0)
                ((int *)p->m_stats)[index] = 0;
        }
        return 0;
    }
    }
    return 0;
}

ux_mem_stats::ux_mem_stats()
{
    pad0 = 0;
    pages = 0;
    pad8 = 0;
    peak = 0;
    pad10 = 0;
}
