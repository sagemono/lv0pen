#define UX_FREE_PAGES_UNIT
#define SIGNAL_ALL_PID
#define ADDRESS_SPACE_CTOR_INT
#define UX_PROCESS_CONST_PAGE
#define CORE_VA_U64
#define UX_PROCESS_UNIT
#include "ux_process.h"
#include "ux_fs.h"
#include "ux_user_program_loader.h"
#include "cellos_core.h"
#include "ux_pthread.h"
#include "loader_param.h"

#define PROCESS_CC "../src/UX/Kernel/Process.cc"

struct core_thread_state {
    char pad[0x70];
    u64 state;
};
core_thread_state *thread_state(ThreadContext *ctx);

class PagePool {
public:
    u64 allocateContiguousPages(u32 npages, u64 align, core_status *st);
};
extern PagePool *g_page_pool;
void release_pages(u64 start, u64 end);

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

class split_console_file : public fs_file {
public:
    split_console_file(const char *name, int id);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);
    char m_pad[888 - 0x360];
};

fs_dir *get_stdlc_root();

void pulse_hid1();

extern ProtectionPage *g_spare_page;
extern u64 g_user_stack_base;

process_slot g_processes[UX_MAX_PROCESSES];
int g_next_pid;
int g_process_count;

Process *Process::get(int pid)
{
    if ((unsigned int)pid > UX_MAX_PROCESSES - 1)
        return 0;
    return g_processes[pid].process;
}

void Process::set_exec_info(u64 v)
{
    m_exec_info = v;
}

u64 Process::exec_info()
{
    return m_exec_info;
}

__attribute__((used)) inline void Process::remove()
{
    process_slot *s = &g_processes[m_pid];
    g_process_count--;
    s->flags = 0;
    s->process = 0;
}

void Process::reset_handlers()
{
    for (int i = 0; i < UX_MAX_SIGNALS; i++)
        if (m_handlers[i] > 1)
            m_handlers[i] = 0;
}

bool Process::is_zombie()
{
    return g_processes[m_pid].flags & 1;
}

ux_loader *Process::set_loader(ux_loader *l)
{
    ux_loader *old = m_loader;
    m_loader = l;
    return old;
}

__attribute__((used)) inline int Process::add_file(fs_file *f)
{
    for (int i = 0; i < UX_MAX_FILES; i++) {
        if (!m_files[i].used) {
            m_files[i].used = 1;
            m_files[i].file = f;
            m_files[i].flags = 0;
            return i;
        }
    }
    return -1;
}

fs_file *Process::get_file(int fd)
{
    if ((unsigned int)fd <= UX_MAX_FILES - 1 && m_files[fd].used)
        return m_files[fd].file;
    return 0;
}

u64 Process::fd_flags(long fd)
{
    return m_files[fd].flags;
}

void Process::set_fd_flags(long fd, u64 flags)
{
    m_files[fd].flags = flags;
}

void Process::free_fd(long fd)
{
    m_files[fd].used = 0;
}

void Process::add_child(ux_link *child)
{
    if (&m_children != child)
        m_children.link_before(child);
}

fs_dir *Process::set_cwd(fs_dir *cwd)
{
    fs_dir *old = m_cwd;
    m_cwd = cwd;
    return old;
}

void Process::swap_handler(long sig, u64 *h)
{
    u64 *slot = &m_handlers[sig - 1];
    u64 old;
    ux_memcpy(&old, slot, 8);
    ux_memcpy(slot, h, 8);
    ux_memcpy(h, &old, 8);
}

void Process::get_handler(long sig, u64 *h)
{
    ux_memcpy(h, &m_handlers[sig - 1], 8);
}

void Process::inherit_handlers()
{
    ux_memcpy(m_handlers, m_parent->m_handlers, sizeof m_handlers);
}

ux_list_node *Process::unmap_region(u64 addr, bool keep)
{
    vm_mapping *m = m_regions->lookup(addr);
    ux_list_node *head = &m->m_pages;
    u64 page = g_page_size;
    for (ux_list_node *n = head->m_next; head != n; n = n->m_next) {
        user_mapping *u = (user_mapping *)n;
        u->unmap();
        if (keep) {
            u->release();
        } else if (ux_mem_stats *s = m_stats) {
            s->pages = s->pages - u->m_size / page;
            if (s->peak < s->pages)
                s->peak = s->pages;
        }
    }
    if (keep)
        return 0;
    ux_list_node *first = 0;
    if (&m->m_pages != m->m_pages.m_next) {
        ux_list_node *last = m->m_pages.m_prev;
        first = m->m_pages.m_next;
        last->m_next = first;
        first->m_prev = last;
        m->m_pages.m_next = &m->m_pages;
        m->m_pages.m_prev = &m->m_pages;
    }
    return first;
}

int Process::unmap(u64 addr, u64 npages)
{
    vm_mapping *m = m_regions->lookup(addr);
    int rc = -11;
    if (m != 0 && m->m_size == npages * g_page_size) {
        unmap_region(addr, true);
        m_regions->free(addr);
        return 0;
    }
    return rc;
}

ux_list_node *Process::unmap_keep(u64 addr, bool keep)
{
    m_regions->lookup(addr);
    ux_list_node *r = unmap_region(addr, keep);
    m_regions->free(addr);
    return r;
}

vm_mapping *Process::map_pages(u64 npages)
{
    return m_regions->map(npages);
}

int Process::unmap_pages(u64 addr, u64 size, int release)
{
    m_vm->unmap_range(addr, size);
    if (release)
        m_regions->free(addr);
    return 0;
}

int Process::map(u64 *addr, u64 phys, u64 size, u32 prot)
{
    core_status st(0, 0);
    u64 a = *addr;
    if (a == 0) {
        u64 page = g_page_size;
        if (m_regions->allocate_pages((size + page - 1) / page, addr, 0) != 0) {
            *addr = 0;
            return 13;
        }
        a = *addr;
    }
    long r = m_vm->map_range(a, phys, size, prot, &st);
    return r == -1 ? 13 : 0;
}

long Process::alloc_pages(u64 n)
{
    core_status st(0, 0);
    unsigned long phys = g_page_pool->allocateContiguousPages(n, 1, &st);
    if (__builtin_expect(phys != -1, 1)) {
        u64 size = n * g_page_size;
        u64 pow2 = 1UL << (64 - __builtin_clzl(size - 1));
        if (size != pow2)
            release_pages(phys + size, phys + pow2);
    }
    return phys;
}

long Process::alloc_counted(u64 n)
{
    if (ux_mem_stats *s = m_stats)
        s->add(n);
    return alloc_pages(n);
}

u64 Process::translate(u64 addr)
{
    core_status st(0, 0);
    u64 r = m_space->translate(addr, &st);
    return r == (u64)-1 ? 0 : r;
}

int Process::clone_loader()
{
    return m_loader->clone(m_parent->m_loader);
}

__attribute__((used)) inline void Process::signal(int sig)
{
    if (m_thread != 0)
        m_thread->send_signal(sig);
}

void Process::detach_thread()
{
    m_thread->set_domain(0);
    PThread *t = m_thread;
    m_thread = 0;
    t->m_process = 0;
}

void Process::attach_thread(PThread *t)
{
    m_thread = t;
    t->m_process = this;
    t->set_domain(m_vm);
}

void Process::set_address_space(AddressProtectionDomain *vm, vm_region_manager *regions)
{
    m_vm = vm;
    m_space = vm->getAddressSpace();
    m_regions = regions;
    regions->m_60 = (u64)this;
}

static inline bool is_child(ux_resource *r, u64 key, int kind)
{
    return r->m_key == key && kind == r->m_kind;
}

ux_resource *Process::find_child(u64 key, int kind)
{
    ux_resource *r;
    for (r = (ux_resource *)m_children.m_next; r != (ux_resource *)&m_children;
         r = (ux_resource *)r->m_next)
        if (is_child(r, key, kind))
            return r;
    return 0;
}

void Process::split_console()
{
    u64 split = 0;
    loader_param_get(loader_params(), "pme.console.split", &split);
    if (split == 0 || m_console != 0)
        return;
    m_files[0].file->close(0);
    m_files[0].used = 0;
    m_files[1].file->close(0);
    m_files[1].used = 0;
    m_files[2].file->close(0);
    m_files[2].used = 0;
    m_console = new (std::nothrow) split_console_file("pme.console", m_pid + 1000);
    fs_node_status((fs_node *)m_console);
    add_file(m_console);
    m_files[0].file->open();
    add_file(m_console);
    m_files[1].file->open();
    add_file(m_console);
    m_files[2].file->open();
}

Process *Process::find_exited_child(long *count)
{
    Process *found = 0;
    *count = 0;
    for (int i = 0; i < UX_MAX_PROCESSES; i++) {
        Process *c = g_processes[i].process;
        if (c == 0)
            continue;
        int ppid = 0;
        if (c->m_parent != 0)
            ppid = c->m_parent->m_pid;
        if (m_pid != ppid)
            continue;
        ++*count;
        if (found == 0 && (g_processes[i].flags & 1)) {
            found = c;
            g_processes[i].flags &= ~1UL;
        }
    }
    return found;
}

bool Process::region_is(u64 addr, u64 size)
{
    vm_mapping *m = m_regions->lookup(addr);
    if (m == 0)
        return false;
    u64 total = 0;
    ux_list_node *h = &m->m_pages;
    for (ux_list_node *n = h->m_next; n != h; n = n->m_next)
        total += ((user_mapping *)n)->m_size;
    int ne = total != size;
    if (ne)
        return false;
    return true;
}

Process::Process(Process *parent)
    : m_pid(0), m_parent(parent), m_space(0), m_vm(0), m_regions(0), m_exec_info(0),
      m_thread(0), m_loader(0), m_exit_code(0), m_alarm(this), m_858(0),
      m_children(0, 0), m_cwd(0), m_console(0), m_stats(0)
{
    int pid = g_next_pid;
    while (g_processes[pid].process != 0)
        if (++pid > UX_MAX_PROCESSES - 1)
            pid = 0;
    g_next_pid = pid + 1;
    if (pid + 1 > UX_MAX_PROCESSES - 1)
        g_next_pid = 0;
    g_processes[pid].flags = 0;
    g_processes[pid].process = this;
    m_pid = pid;
    g_process_count++;
    for (int i = 0; i < UX_MAX_SIGNALS; i++)
        m_handlers[i] = 0;
    if (parent != 0) {
        ux_memcpy(m_files, parent->m_files, sizeof m_files);
        for (int i = 0; i < UX_MAX_FILES; i++) {
            ux_fd *d = &m_files[i];
            if (d->used && d->file != 0 && d->file->open() != 0) {
                d->file = 0;
                d->used = 0;
            }
        }
        m_cwd = parent->m_cwd;
        m_858 = parent->m_858;
        m_cwd->open();
    } else {
        ux_memset(m_files, 0, sizeof m_files);
        fs_file *std = (fs_file *)get_stdlc_root();
        add_file(std);
        add_file(std);
        add_file(std);
        fs_dir *cwd = 0;
        fs_core::instance()->namei("/std", (fs_node **)&cwd, 0);
        m_cwd = cwd;
        cwd->open();
    }
    m_children.m_next = &m_children;
    m_children.m_prev = &m_children;
    if (g_ux_verbose)
        m_stats = new (std::nothrow) ux_mem_stats;
}

void Process::signal_all(int sig, int)
{
    for (int i = 0; i < UX_MAX_PROCESSES; i++) {
        Process *p = g_processes[i].process;
        if (p != 0)
            p->signal(sig);
    }
}

void Process::free_pages(u64 phys, u64 n, u64)
{
    if (ux_mem_stats *s = m_stats)
        s->add(-n);
    u64 end = phys;
    end += n * g_page_size;
    release_pages(phys, end);
}

int Process::copy_address_space()
{
    core_status st(0, 0);
    int rc = 13;
    u32 n = m_parent->m_vm->page_count();
    ProtectionPage **pages = (ProtectionPage **)std::malloc(8UL * n);
    if (pages != 0) {
        rc = 0;
        m_parent->m_vm->get_pages(pages, (int *)&n, &st);
        if (n != 0) {
            u64 page = g_page_size;
            u64 limit = g_user_stack_base;
            u32 i = 0;
            do {
                ProtectionPage *pp = pages[i++];
                if (pp->virtual_address() < limit) {
                    if (m_stats != 0)
                        m_stats->pad0++;
                    long phys = alloc_pages(1);
                    if (phys == -1) {
                        rc = 13;
                        break;
                    }
                    u64 va = pp->virtual_address();
                    u64 src = pp->real_address();
                    u32 state = pp->state();
                    if (va - 0xA0000000UL <= 0x0FFFFFFF)
                        va = 0;
                    ux_memcpy((void *)phys, (void *)src, page);
                    rc = map(&va, phys, page, state);
                    if (rc != 0) {
                        if (m_stats != 0)
                            m_stats->pad0--;
                        release_pages(phys, phys + page);
                        break;
                    }
                }
            } while (i < n);
        }
        pulse_hid1();
        m_exec_info = m_parent->m_exec_info;
        std::free(pages);
    }
    return rc;
}

int Process::release_address_space()
{
    if (m_space != 0 && m_vm != 0 && m_space->is_attached(m_vm)) {
        core_status st(0, 0);
        u32 total = m_vm->page_count();
        int got = 0;
        if (total != 0) {
            ProtectionPage **pages = (ProtectionPage **)std::malloc(8UL * total);
            if (pages == 0) {
                pages = &g_spare_page;
                got = 1;
            } else {
                got = total;
            }
            s64 limit = g_user_stack_base;
            s64 page = g_page_size;
            for (u32 done = 0; done < total;) {
                u32 i = 0;
                m_vm->get_pages(pages, &got, &st);
                for (; i < got; i++) {
                    u64 va = pages[i]->virtual_address();
                    u64 ra = pages[i]->real_address();
                    if (va >= limit)
                        continue;
                    if (va - 0xA0000000UL <= 0x0FFFFFFF) {
                        if (g_ux_verbose)
                            UX_INFO(PROCESS_CC, 503,
                                    "cleanup: LEAK pid = %d(%d), vaddr = %p, kaddr = %p\n",
                                    m_pid, m_parent->m_pid, va, ra);
                        continue;
                    }
                    m_vm->unmap_range(va, page);
                    m_regions->free(va);
                    if (m_stats != 0)
                        m_stats->pad0--;
                    release_pages(ra, ra + page);
                }
                done += i;
            }
            if (pages != &g_spare_page)
                std::free(pages);
        }
        if ((long)m_vm->detachAddressSpace(&st) == -1)
            return st.code();
        m_regions->~vm_region_manager();
        m_vm->AddressProtectionDomain::~AddressProtectionDomain();
        m_space->AddressSpace::~AddressSpace();
        std::free(m_regions);
        std::free(m_vm);
        std::free(m_space);
        m_regions = 0;
        m_vm = 0;
        m_space = 0;
    }
    return 0;
}

Process::~Process()
{
    release_address_space();
    if (m_loader != 0) {
        m_loader->destroy();
        m_loader = 0;
    }
    if (m_thread != 0) {
        delete m_thread;
        m_thread = 0;
    }
    if (m_console != 0) {
        delete m_console;
        m_console = 0;
    }
}

void Process::destroy()
{
    this->~Process();
    std::free(this);
}

Process *Process::create(Process *parent, int mode)
{
    if (g_process_count > UX_MAX_PROCESSES - 1)
        return 0;
    core_status st(0, 0);
    AddressSpace *as = 0;
    AddressProtectionDomain *apd = 0;
    ux_loader *loader = 0;
    vm_region_manager *regions = 0;
    Process *p;
    if (mode == 1) {
        void *m = std::malloc(sizeof(AddressSpace));
        if (m == 0)
            return 0;
        as = new (m) AddressSpace(0);
        m = std::malloc(sizeof(AddressProtectionDomain));
        if (m == 0)
            goto free_as;
        apd = new (m) AddressProtectionDomain(0);
        if (apd->attachAddressSpace(as) != 0)
            goto free_apd;
        m = std::malloc(sizeof(ux_loader));
        if (m == 0)
            goto free_apd;
        loader = new (m) ux_loader;
        m = std::malloc(sizeof(vm_region_manager));
        if (m == 0)
            goto free_loader;
        regions = new (m) vm_region_manager(0xA0000000UL, 0x10000000);
        regions->init();
    }
    p = new Process(parent);
    if (p != 0) {
        if (mode == 1) {
            p->m_vm = apd;
            p->m_space = apd->getAddressSpace();
            regions->m_60 = (u64)p;
            p->m_loader = loader;
            p->m_regions = regions;
        }
        return p;
    }
    if (regions != 0) {
        regions->~vm_region_manager();
        std::free(regions);
    }
free_loader:
    if (loader != 0)
        loader->destroy();
free_apd:
    if (apd != 0) {
        if (apd->getAddressSpace() != 0 && apd->detachAddressSpace(&st) != as)
            UX_FATAL(PROCESS_CC, 186,
                     "fail detachAddressSpace (multiple errors occured) (%d)\n", st.code());
        apd->AddressProtectionDomain::~AddressProtectionDomain();
        std::free(apd);
    }
free_as:
    if (as == 0)
        return 0;
    as->AddressSpace::~AddressSpace();
    std::free(as);
    return 0;
}

void Process::terminate(int code)
{
    ((fs_file *)m_loader->m_file)->close(0);
    for (int i = 0; i < UX_MAX_FILES; i++) {
        ux_fd *d = &m_files[i];
        if (d->used && d->file != 0) {
            d->file->close(0);
            d->used = 0;
        }
    }
    m_cwd->close();
    while (m_children.m_next != &m_children)
        delete m_children.m_next;
    if (m_alarm.m_deadline != 0) {
        m_alarm.m_deadline = 0;
        ux_list_node *prev = m_alarm.m_prev, *next = m_alarm.m_next;
        prev->m_next = next;
        next->m_prev = prev;
        m_alarm.m_next = &m_alarm;
        m_alarm.m_prev = &m_alarm;
    }
    g_processes[m_pid].flags |= 1;
    for (int i = 1; i < UX_MAX_PROCESSES; i++) {
        Process *c = g_processes[i].process;
        if (c == 0)
            continue;
        int ppid = 0;
        if (c->m_parent != 0)
            ppid = c->m_parent->m_pid;
        if (m_pid != ppid)
            continue;
        c->m_parent = g_processes[0].process;
        if (g_processes[i].flags & 1) {
            c->remove();
            g_dead_threads.send((u64)c->m_thread);
        }
    }
    PThread *t = m_parent->m_thread;
    if (t != 0 && (t->m_flags & 1) && thread_state((ThreadContext *)t)->state == 6)
        t->wake(0);
    m_parent->signal(17);
    release_address_space();
    m_exit_code = code;
    set_dispatchable(0);
    u32 ec = m_thread->terminate();
    if (ec != 0)
        UX_ERROR(PROCESS_CC, 390, "terminateProcess(): ec = %d\n", ec);
    if (m_parent == 0 || m_parent->m_pid == 0) {
        remove();
        g_dead_threads.send((u64)m_thread);
    }
}

__attribute__((used)) inline u64 Process::contiguous(u64 addr, u64 len, u64 *phys)
{
    u64 page = g_page_size;
    u64 mask = -page;
    u64 end = 0;
    u64 total = 0;
    *phys = 0;
    for (;;) {
        long ra;
        {
            core_status st(0, 0);
            ra = m_space->translate(addr, &st);
            if (ra == -1)
                break;
        }
        bool same = end == (u64)ra;
        bool first = end == 0;
        u64 next = (ra + page) & mask;
        u64 size = next - ra;
        addr = (addr + page) & mask;
        end = next;
        if (ra == 0)
            break;
        if (*phys == 0)
            *phys = ra;
        if (!first && !same)
            break;
        total += size;
        if (total >= len)
            break;
    }
    return total > len ? len : total;
}

int Process::map_list(u64 addr, u64 size, ux_list_node *list)
{
    user_mapping head(0, 0);
    list->link_before(&head);
    for (; list != &head; list = list->m_next) {
        user_mapping *u = (user_mapping *)list;
        int rc = u->map(addr);
        if (rc != 0)
            return rc;
        addr += u->m_size;
        if (ux_mem_stats *s = m_stats)
            s->add(u->m_size / g_page_size);
    }
    head.unlink();
    return 0;
}

int Process::copy_user(u64 uaddr, char *buf, u64 len, u64 align, int to_user, u64 *done)
{
    if (align == 0 || (uaddr & (align - 1)) != 0)
        return -23;
    u64 n = 0;
    while (n < len) {
        u64 phys;
        u64 c = contiguous(uaddr, len - n, &phys);
        if (c == 0) {
            if (n == 0)
                return -5;
            break;
        }
        if (to_user)
            ux_memcpy((void *)phys, buf + n, c);
        else
            ux_memcpy(buf + n, (void *)phys, c);
        n += c;
        uaddr += c;
    }
    if (done != 0)
        *done = n;
    return 0;
}

void processes_init()
{
    ux_memset(g_processes, 0, sizeof(g_processes));
    g_processes_ready = 1;
}
