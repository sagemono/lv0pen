#ifndef LV1_UX_PROCESS_H
#define LV1_UX_PROCESS_H

#include "ux_runtime.h"
#include "ux_resource.h"
#include "cellos_std.h"
#include "ux_timer.h"

class core_status;
class PThread;
class AddressSpace;
class AddressProtectionDomain;
class ux_loader;

class fs_file;
class fs_dir;

struct ux_fd {
    u8 used;
    fs_file *file;
    u64 flags;
};

typedef ux_list_node ux_link;

struct ux_mem_stats {
    int pad0;
    int pages;
    int pad8;
    int peak;
    int pad10;

    ux_mem_stats();
    void add(int n)
    {
        pages += n;
        if (peak < pages)
            peak = pages;
    }
};

enum { UX_MAX_PROCESSES = 32, UX_MAX_FILES = 20, UX_MAX_SIGNALS = 192 };

class Process {
public:
    static void *operator new(unsigned long n) throw() { return std::malloc(n); }
    static void operator delete(void *p) { std::free(p); }

    Process(Process *parent);
    ~Process();

    static Process *get(int pid);
    void set_exec_info(u64 v);
    u64 exec_info();
    void remove();
    void reset_handlers();
    bool is_zombie();
    ux_loader *set_loader(ux_loader *l);
    int add_file(fs_file *f);
    fs_file *get_file(int fd);
    u64 fd_flags(long fd);
    void set_fd_flags(long fd, u64 flags);
    void free_fd(long fd);
    void add_child(ux_link *child);
    fs_dir *set_cwd(fs_dir *cwd);
    void swap_handler(long sig, u64 *h);
    void get_handler(long sig, u64 *h);
    void inherit_handlers();
    ux_list_node *unmap_region(u64 addr, bool keep);
    int unmap(u64 addr, u64 npages);
    ux_list_node *unmap_keep(u64 addr, bool keep);
    vm_mapping *map_pages(u64 npages);
    int unmap_pages(u64 addr, u64 size, int release);
    int map(u64 *addr, u64 phys, u64 size, u32 prot);
    long alloc_pages(u64 n);
    long alloc_counted(u64 n);
    u64 translate(u64 addr);
    int clone_loader();
    void signal(int sig);
    void detach_thread();
    void attach_thread(PThread *t);
    void set_address_space(AddressProtectionDomain *vm, vm_region_manager *regions);
    ux_resource *find_child(u64 key, int kind);
    void split_console();
    Process *find_exited_child(long *count);
    bool region_is(u64 addr, u64 size);
#ifdef SIGNAL_ALL_PID
    static void signal_all(int sig, int pid);
#else
    static void signal_all(int sig);
#endif
#ifdef UX_FREE_PAGES_UNIT
    void free_pages(u64 phys, u64 n, u64 unit);
#else
    void free_pages(u64 phys, u64 n);
#endif
    int copy_address_space();
    int release_address_space();
    void destroy();
    static Process *create(Process *parent, int mode);
    void terminate(int code);
    u64 contiguous(u64 addr, u64 len, u64 *phys);
#ifdef UX_PROCESS_UNIT
    int map_list(u64 addr, u64 size, ux_list_node *list);
#else
    long map_list(u64 addr, u64 size, ux_list_node *list);
#endif
    int copy_user(u64 uaddr, char *buf, u64 len, u64 align, int to_user, u64 *done);

    int m_pid;
    Process *m_parent;
    AddressSpace *m_space;
    AddressProtectionDomain *m_vm;
    vm_region_manager *m_regions;
    u64 m_exec_info;
    PThread *m_thread;
    u64 m_handlers[UX_MAX_SIGNALS];
    ux_loader *m_loader;
    ux_fd m_files[UX_MAX_FILES];
    int m_exit_code;
    alarm_timer m_alarm;
    u64 m_858;
    ux_resource m_children;
    fs_dir *m_cwd;
    fs_file *m_console;
    ux_mem_stats *m_stats;
};

struct process_slot {
    u64 flags;
    Process *process;
};
extern u8 g_processes_ready;
extern process_slot g_processes[UX_MAX_PROCESSES];

void processes_init();
extern int g_next_pid;
extern int g_process_count;
#ifdef UX_PROCESS_CONST_PAGE
extern const u64 g_page_size;
#else
extern u64 g_page_size;
#endif
extern u8 g_ux_verbose;

#endif
