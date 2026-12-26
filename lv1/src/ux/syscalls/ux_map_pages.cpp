#define UX_FREE_PAGES_UNIT
#include "ux_fs.h"
#include "ux_region_manager.h"

class user_mapping : public ux_list_node {
public:
    user_mapping(u64 phys, u64 size);
    virtual ~user_mapping();
    virtual void release();

    void unmap();
    int map(u64 addr);

    Process *m_process;
    u64 m_phys;
    u64 m_size;
    u64 m_addr;
};

class user_pages : public user_mapping {
public:
    user_pages(u64 phys, u64 size, u64 unit);
    virtual ~user_pages();
    virtual void release();

    u64 m_unit;
};

int ux_map_pages(u64 uaddr, u64 npages, u64 unit)
{
    if (npages == 0 || unit == 0 || (unit != 1 && npages != unit))
        return -11;
    Process *p = current_pthread()->m_process;
    u64 addr = 0;
    if (p->copy_user(uaddr, (char *)&addr, 8, 8, 0, 0) != 0)
        return -256;
    vm_mapping *list = p->map_pages(npages);
    if (list == 0)
        return -9;
    u64 done = 0;
    u64 page = g_page_size;
    u64 run = unit * page;
    u64 vaddr = list->m_vaddr;
    u64 start = vaddr;
    u64 prev = 0;
    u64 next = 0;
    for (;;) {
        user_pages *m = new (std::nothrow) user_pages(0, 0, unit);
        if (m == 0)
            goto fail;
        {
            u64 got = 0;
            u64 first = 0;
            while (got < npages - done) {
                if (next == 0) {
                    next = p->alloc_counted(unit);
                    if (next == (u64)-1)
                        goto fail_m;
                }
                if (first == 0) {
                    got += unit;
                    first = next;
                    m->m_phys = next;
                    m->m_size = page * got;
                } else {
                    if (prev + run != next)
                        break;
                    got += unit;
                    m->m_size = page * got;
                }
                prev = next;
                next = 0;
            }
            if (m->map(vaddr) != 0)
                goto fail_m;
            done += got;
            list->append_pages(m);
            u64 size = m->m_size;
            if (npages <= done)
                break;
            vaddr += size;
            continue;
        }
    fail_m:
        delete m;
    fail:
        p->unmap(start, npages);
        return -9;
    }
    p->copy_user(uaddr, (char *)&start, 8, 8, 1, 0);
    return 0;
}

int ux_unmap_pages(u64 addr, u64 npages)
{
    Process *p = current_pthread()->m_process;
    return p->unmap(addr, npages);
}

user_mapping::user_mapping(u64 phys, u64 size)
    : m_process(0), m_phys(phys), m_size(size), m_addr(0)
{
}

void user_mapping::release()
{
}

__attribute__((used)) inline void user_mapping::unmap()
{
    m_process->unmap_pages(m_addr, m_size, 0);
    m_addr = 0;
    m_process = 0;
}

int user_mapping::map(u64 addr)
{
    Process *p = current_pthread()->m_process;
    m_process = p;
    int rc = p->map(&addr, m_phys, m_size, 11);
    if (rc == 0)
        m_addr = addr;
    return rc;
}

user_mapping::~user_mapping()
{
    if (m_addr != 0)
        unmap();
}

__attribute__((used)) inline void user_pages::release()
{
    Process *p = current_pthread()->m_process;
    p->free_pages(m_phys, m_size / g_page_size, m_unit);
    m_size = 0;
    m_phys = 0;
}

user_pages::user_pages(u64 phys, u64 size, u64 unit)
    : user_mapping(phys, size)
{
    m_unit = unit;
}

user_pages::~user_pages()
{
    this->user_mapping::~user_mapping();
    if (m_phys != 0 && m_size != 0)
        user_pages::release();
}
