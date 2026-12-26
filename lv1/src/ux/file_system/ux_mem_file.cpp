#include "ux_mem_file.h"
#include "ux_region_manager.h"
#include "pmpi.h"

class core_segment {
public:
    core_segment(u64 real, u64 size);
    virtual ~core_segment();
    int map(u64 vaddr);

    char m_pad8[48];
};

int mem_file::read(u64, u64, u64, u64 *)
{
    return -20;
}

int mem_file::write(u64, u64, u64, u64 *)
{
    return -20;
}

void mem_file::pread(void *, u64, u64)
{
}

bool mem_file::can_map()
{
    return true;
}

int mem_file::open()
{
    return fs_file::open();
}

mem_file::~mem_file()
{
}

mem_file::mem_file(const char *name, u64 io_max, u64 device)
    : fs_file(name, io_max, 0, 1024)
{
    m_device = device;
}

int mem_file::map(u64 addr, u64 size, int, int, u64 *vaddr)
{
    Process *p = current_pthread()->m_process;
    u64 page = g_page_size;
    u64 npages = ((page + size - 1) & -page) / page;
    vm_mapping *m = p->map_pages(npages);
    if (m == 0)
        return -9;
    u64 base = m->m_vaddr;
    u64 start = 0, len = 0, type = 0, shift = 0, attr = 0;
    if (size != 0) {
        u64 cur = addr;
        u64 va = base;
        u64 done = 0;
        do {
            if (kernel_query_region_of(m_device, cur, &start, &len, &type, &shift, &attr) != 0
                || type != 3 || shift == 0) {
                p->unmap(base, npages);
                return -5;
            }
            if (size - done < len)
                len = size - done;
            u64 want = len;
            u64 mapped = 0;
            u64 real = 0;
            while (want != 0) {
                u64 chunk = 1UL << shift;
                u64 next = 0;
                u64 at = cur;
                u64 run = 0;
                u64 expect = 0;
                if (cur != cur / chunk * chunk) {
                    kernel_lpar_translate(m_device, cur, &next);
                    at = (cur + chunk - 1) & -chunk;
                    run = at - cur;
                    expect = run + next;
                }
                while (run < want) {
                    int rc = kernel_lpar_translate(m_device, at, &next);
                    at += chunk;
                    if (rc == -6)
                        break;
                    if (expect != 0 && expect != next)
                        break;
                    expect = next + chunk;
                    run += chunk;
                }
                if (run == 0)
                    break;
                u64 have = len;
                kernel_lpar_translate(m_device, cur, &real);
                void *mem = operator new(sizeof(core_segment), std::nothrow);
                if (mem == 0) {
                    p->unmap(base, npages);
                    return -9;
                }
                u64 n = run > have ? have : run;
                n = -page & (page + n - 1);
                core_segment *s = new (mem) core_segment(real, n);
                if (s->map(va) != 0) {
                    delete s;
                    p->unmap(base, npages);
                    return -9;
                }
                mapped += n;
                m->append_pages((ux_list_node *)s);
                want = len;
                cur += n;
                va += n;
                done += n;
                if (len <= mapped)
                    break;
            }
        } while (done < size);
    }
    *vaddr = base;
    return 0;
}
