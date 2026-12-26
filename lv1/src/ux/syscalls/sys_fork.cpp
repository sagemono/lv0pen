#include "ux_fs.h"

class ux_loader {
public:
    u64 entry();

    fs_file *m_file;
};

extern u64 g_user_stack_size;
extern u64 g_user_stack_base;

int sys_fork()
{
    PThread *self = current_pthread();
    Process *parent = self->m_process;
    Process *child = Process::create(parent, 1);
    if (child == 0)
        return -2;
    PThread *t = PThread::create(4, self, 1);
    switch ((int)__builtin_expect(t != 0, 0)) {
    case 0:
        break;
    default:
        if (child->m_stats != 0)
            child->m_stats->pad0 += 4;
        child->attach_thread(t);
        if (child->copy_address_space() == 0 && t->attach(child->m_vm)) {
            if (child->m_stats != 0)
                child->m_stats->pad0 += 3;
            u64 stack = g_user_stack_base;
            memcpy_stub((void *)child->translate(stack), (void *)parent->translate(stack),
                        g_user_stack_size);
            if (child->clone_loader() == 0) {
                fs_file *f = child->m_loader->m_file;
                if (f->open() == 0) {
                    child->inherit_handlers();
                    memcpy_stub(&t->m_kcontext, self->active_context(), sizeof t->m_kcontext);
                    t->m_kcontext.m_regs[5] = 0;
                    t->set_override(&t->m_kcontext);
                    u64 *entry = (u64 *)child->translate(child->m_loader->entry());
                    t->set_entry(*entry, 0);
                    t->start();
                    return child->m_pid;
                }
                f->close(0);
            }
        }
    }
    child->remove();
    child->destroy();
    return -2;
}
