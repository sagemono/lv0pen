#define UX_FREE_PAGES_UNIT
#include "ux_fs.h"

int sys_brk(u64 addr)
{
    if (addr < 0xC0000000UL)
        goto fail;
    if (addr > 0xCFFFFFFFUL)
        return -1;
    {
        Process *p = current_pthread()->m_process;
        u64 page = g_page_size;
        if (addr % page != 0)
            return -1;
        u64 brk = p->exec_info();
        for (u64 left = addr - brk; left != 0; left -= page) {
            long phys = p->alloc_counted(1);
            if (phys == -1)
                goto fail;
            if (p->map(&brk, phys, page, 0xB) != 0) {
                p->free_pages(phys, 1, 1);
                return -1;
            }
            brk += page;
        }
        p->set_exec_info(addr);
        return 0;
    }
fail:
    return -1;
}
