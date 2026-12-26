#include "ux_spu_thread.h"

extern u64 g_spu_ls_size;

spu_context::~spu_context()
{
    if (m_class1 != 0)
        delete m_class1;
    if (m_class2 != 0)
        delete m_class2;
    if (m_timer != 0)
        delete m_timer;
    if (m_ls_mapped != 0)
        m_owner->unmap_pages(m_ls_mapped, 4096, 1);
    if (m_spu != 0) {
        kernel_destruct_logical_spe(m_spu);
        m_spu = 0;
    }
}

spu_context::spu_context(u64 spu, u64 a0, u64 a1, u64 a2, u64 a3, u64 ls)
    : ux_resource(spu, 2)
{
    m_ls_mapped = 0;
    m_spu = spu;
    m_args[0] = a0;
    m_args[1] = a1;
    m_args[2] = a2;
    m_args[3] = a3;
    m_ls = ls;
    m_mailbox = 0;
    m_class1 = 0;
    m_class2 = 0;
    m_timer = 0;
    u64 phys = 0;
    kernel_lpar_translate(1, ls, &phys);
    Process *p = current_pthread()->m_process;
    m_owner = p;
    int rc = p->map(&m_ls_mapped, phys, g_spu_ls_size, 11);
    if (rc != 0) {
        m_status = rc;
        return;
    }
    m_class1 = new (std::nothrow) spu_class1_handler(spu);
    rc = irq_thread_status(m_class1);
    if (rc != 0) {
        m_status = rc;
        m_class1 = 0;
        return;
    }
    m_class2 = new (std::nothrow) spu_class2_handler(spu);
    rc = irq_thread_status(m_class2);
    if (rc != 0) {
        m_status = rc;
        m_class2 = 0;
        return;
    }
    m_owner->add_child((ux_link *)this);
    m_status = 0;
}
