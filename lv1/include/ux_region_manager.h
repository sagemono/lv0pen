#ifndef LV1_UX_REGION_MANAGER_H
#define LV1_UX_REGION_MANAGER_H

#include "ux_runtime.h"
#include "cellos_std.h"

#ifndef UX_LIST_NODE_ATTR
#define UX_LIST_NODE_ATTR
#endif
class ux_list_node {
public:
    ux_list_node() UX_LIST_NODE_ATTR { m_prev = this; m_next = this; }
    virtual ~ux_list_node() UX_LIST_NODE_ATTR { }

    void unlink()
    {
        ux_list_node *prev = m_prev;
        ux_list_node *next = m_next;
        prev->m_next = next;
        next->m_prev = prev;
        m_next = this;
        m_prev = this;
    }
    void link_before(ux_list_node *n)
    {
        ux_list_node *p = m_prev;
        n->m_next = this;
        n->m_prev = p;
        m_prev = n;
        p->m_next = n;
    }

    ux_list_node *m_prev;
    ux_list_node *m_next;
};

class free_region;

class region : public ux_list_node {
public:
    region(u64 base, u64 size);
#ifdef REGION_MANAGER_UNIT
    region() : m_base(0), m_size(0), m_free(0) { }
#endif
    virtual ~region();

    region *next() { return (region *)m_next; }
    region *prev() { return (region *)m_prev; }

    u64 m_base;
    u64 m_size;
    free_region *m_free;
};

class free_region : public ux_list_node {
public:
    free_region(region *r) : m_region(r) { }

    free_region *next() { return (free_region *)m_next; }

    region *m_region;
};

class region_manager {
public:
    region_manager(u64 size);
    virtual ~region_manager();
    virtual int init();
    virtual int allocate(u64 size, u64 align, u64 *base, region *r);
    virtual void free(u64 base);
    virtual bool find(u64 addr, region **out);
    virtual region *find_base(u64 base);
    virtual void insert_free(free_region *f);

    u64 m_size;
    region m_regions;
    free_region m_free;
};

class vm_region_manager;

class core_page_list : public ux_list_node {
public:
    core_page_list(long a, long b);
    ~core_page_list();
#if defined(REGION_MANAGER_UNIT) || defined(CORE_PAGE_LIST_FULL)
    u64 m_process;
    u64 m_phys;
    u64 m_size;
    u64 m_addr;
#endif
};

class vm_mapping : public region {
public:
    vm_mapping(vm_region_manager *owner) : region(0, 0), m_owner(owner), m_vaddr(0), m_pages(0, 0) { }
    virtual ~vm_mapping();

    ux_list_node *take_pages();
    void append_pages(ux_list_node *n);
    void link_pages(ux_list_node *list);

    vm_region_manager *m_owner;
    u64 m_vaddr;
    core_page_list m_pages;
};

class vm_region_manager : public region_manager {
public:
    vm_region_manager(u64 base, u64 size);
    virtual void free(u64 addr);

    vm_mapping *lookup(u64 addr);
    int allocate_pages(u64 npages, u64 *vaddr, vm_mapping *m);
    vm_mapping *map(u64 npages);

    u64 m_60;
    u64 m_base;
};

#endif
