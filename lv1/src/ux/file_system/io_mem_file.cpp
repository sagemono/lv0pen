#include "ux_fs.h"
#include "ux_region_manager.h"
#include "loader_param.h"

class core_segment {
public:
    core_segment(u64 real, u64 size);
    virtual ~core_segment();
    int map(u64 vaddr);

    char m_pad8[48];
};

class io_mem_file : public fs_file {
public:
    io_mem_file(const char *name) __attribute__((used));
    virtual ~io_mem_file();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);
    virtual bool can_map();
    virtual int map(u64 addr, u64 size, int prot, int flags, u64 *vaddr);

    volatile u64 m_base;
    volatile u64 m_offset;
};

int io_mem_file::read(u64, u64, u64, u64 *)
{
    return -20;
}

int io_mem_file::write(u64, u64, u64, u64 *)
{
    return -20;
}

void io_mem_file::pread(void *, u64, u64)
{
}

bool io_mem_file::can_map()
{
    return true;
}

io_mem_file::io_mem_file(const char *name)
    : fs_file(name, 0, 0, 0)
{
    u64 *p = (u64 *)(bp_base(loader_params()) + 0x511C10);
    m_base = p[0];
    m_offset = p[1];
    m_io_max = (1ULL << 42) - (m_offset & ((1ULL << 42) - 1));
}

io_mem_file::~io_mem_file()
{
}

int io_mem_file::map(u64 addr, u64 size, int, int, u64 *vaddr)
{
    u64 len = size;
    u64 page = g_page_size;
    len = (len + page - 1) & -page;
    u64 npages = len / page;
    Process *p = current_pthread()->m_process;
    vm_mapping *m = p->map_pages(npages);
    if (m == 0)
        return -9;
    u64 base = m_base;
    u64 va = m->m_vaddr;
    core_segment *s = new (std::nothrow) core_segment(base + addr, len);
    if (s == 0) {
        p->unmap(va, npages);
        return -9;
    }
    if (s->map(va) != 0) {
        delete s;
        p->unmap(va, npages);
        return -9;
    }
    m->append_pages((ux_list_node *)s);
    *vaddr = va;
    return 0;
}
