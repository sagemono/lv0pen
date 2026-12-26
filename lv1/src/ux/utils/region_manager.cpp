#define REGION_MANAGER_UNIT
#include "ux_region_manager.h"
#include "ux_process.h"

#define REGION_MANAGER_FILE "../src/UX/utils/region_manager.cc"

region::region(u64 base, u64 size)
    : m_base(base), m_size(size), m_free(0)
{
}

region::~region()
{
}

region *region_manager::find_base(u64 base)
{
    region *r = (region *)m_regions.m_next;
    region *head = &m_regions;
    for (; r != head; r = (region *)r->m_next)
        if (r->m_base == base)
            return r;
    return 0;
}

bool region_manager::find(u64 addr, region **out)
{
    region *r = (region *)m_regions.m_next;
    region *head = &m_regions;
    for (; r != head; r = (region *)r->m_next) {
        u64 end = r->m_base + r->m_size;
        if (r->m_base <= addr && addr < end) {
            *out = r;
            return true;
        }
    }
    return false;
}

void region_manager::free(u64 base)
{
    region *r = find_base(base);
    if (r == 0)
        return;
    region *prev = r->prev();
    region *next = r->next();
    free_region *f;
    if (prev->m_free != 0) {
        prev->m_size += r->m_size;
        r->unlink();
        delete r;
        free_region *nf = next->m_free;
        if (nf != 0) {
            next->unlink();
            prev->m_size += next->m_size;
            delete next;
            nf->unlink();
            delete nf;
        }
        f = prev->m_free;
    } else if (next->m_free != 0) {
        next->m_base = r->m_base;
        next->m_size += r->m_size;
        r->unlink();
        delete r;
        f = next->m_free;
    } else {
        f = new (std::nothrow) free_region(r);
        if (f == 0)
            return;
        r->m_free = f;
        insert_free(f);
        return;
    }
    f->unlink();
    insert_free(f);
}

region_manager::region_manager(u64 size)
    : m_size(size), m_regions(), m_free(&m_regions)
{
}

int region_manager::init()
{
    region *r = (region *)std::malloc(sizeof(region));
    if (r == 0) {
        UX_ERROR(REGION_MANAGER_FILE, 52, "couldn't allocate first_free_region...\n");
        return 13;
    }
    free_region *f = (free_region *)std::malloc(sizeof(free_region));
    if (f == 0) {
        UX_ERROR(REGION_MANAGER_FILE, 62, "couldn't allocate first_free_region_p...\n");
        std::free(r);
        return 13;
    }
    ux_list_node *regions = &m_regions;
    ux_list_node *frees = &m_free;
    new (r) region();
    r->m_size = m_size;
    ux_list_node *n = regions->m_next;
    r->m_next = n;
    r->m_prev = regions;
    regions->m_next = r;
    n->m_prev = r;
    new (f) free_region(r);
    n = frees->m_next;
    f->m_next = n;
    f->m_prev = frees;
    frees->m_next = f;
    n->m_prev = f;
    r->m_free = f;
    return 0;
}

void region_manager::insert_free(free_region *f)
{
    for (free_region *n = m_free.next(); n != &m_free; n = n->next()) {
        if (n->m_region->m_size <= f->m_region->m_size) {
            n->link_before(f);
            return;
        }
    }
    m_free.link_before(f);
}

int region_manager::allocate(u64 size, u64, u64 *base, region *r)
{
    free_region *f;
    for (f = m_free.next(); f != &m_free; f = f->next())
        if (f->m_region->m_size >= size)
            break;
    if (f == &m_free)
        return 13;
    region *from = f->m_region;
    if (r == 0) {
        r = new (std::nothrow) region(from->m_base, size);
        if (r == 0)
            return 13;
    } else {
        r->m_base = from->m_base;
        r->m_size = size;
    }
    from->link_before(r);
    from->m_size -= size;
    from->m_base += size;
    if (f->next()->m_region->m_size > from->m_size) {
        f->unlink();
        insert_free(f);
    }
    *base = r->m_base;
    return 0;
}

region_manager::~region_manager()
{
    for (ux_list_node *l = m_free.m_next; l != &m_free; ) {
        ux_list_node *next = l->m_next;
        l->unlink();
        delete l;
        l = next;
    }
    for (ux_list_node *l = m_regions.m_next; l != &m_regions; ) {
        ux_list_node *next = l->m_next;
        l->unlink();
        delete l;
        l = next;
    }
}

void vm_mapping::append_pages(ux_list_node *n)
{
    m_pages.link_before(n);
}

vm_mapping *vm_region_manager::lookup(u64 addr)
{
    if (addr < m_base || m_base + m_size <= addr)
        return 0;
    region *r = 0;
    if (!region_manager::find(addr - m_base, &r))
        return 0;
    return (vm_mapping *)r;
}

void vm_region_manager::free(u64 addr)
{
    region_manager::free(addr - m_base);
}

vm_region_manager::vm_region_manager(u64 base, u64 size)
    : region_manager(size), m_base(base)
{
}

ux_list_node *vm_mapping::take_pages()
{
    ux_list_node *first = 0;
    if (&m_pages != m_pages.m_next) {
        ux_list_node *last = m_pages.m_prev;
        first = m_pages.m_next;
        last->m_next = first;
        first->m_prev = last;
        m_pages.m_next = &m_pages;
        m_pages.m_prev = &m_pages;
    }
    return first;
}

vm_mapping::~vm_mapping()
{
    for (ux_list_node *l = m_pages.m_next; l != &m_pages; ) {
        ux_list_node *next = l->m_next;
        l->unlink();
        delete l;
        l = next;
    }
}

void vm_mapping::link_pages(ux_list_node *list)
{
    list->link_before(&m_pages);
}

int vm_region_manager::allocate_pages(u64 npages, u64 *vaddr, vm_mapping *m)
{
    if (m == 0) {
        m = new (std::nothrow) vm_mapping(this);
        if (m == 0)
            return 13;
    }
    unsigned int rc = region_manager::allocate(npages * g_page_size, 0, vaddr, m);
    if (rc == 0)
        *vaddr += m_base;
    else
        *vaddr = 0;
    m->m_vaddr = *vaddr;
    return rc;
}

vm_mapping *vm_region_manager::map(u64 npages)
{
    vm_mapping *m = new (std::nothrow) vm_mapping(this);
    if (m == 0)
        return 0;
    u64 vaddr = 0;
    if (allocate_pages(npages, &vaddr, m) != 0) {
        delete m;
        m = 0;
    }
    return m;
}
