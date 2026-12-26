#define HOST_WRITE_U64_LEN
#include "ux_runtime.h"
#include "ux_process.h"
#include "cellos_core.h"
#include "ux_pthread.h"
#include "ux_timer.h"
#include "pmpi.h"
#include "ux_ramdisk.h"
#include "ux_user_program_loader.h"
#include "ux_vuart_file.h"
#include "loader_param.h"

static const char main_cc[] = "../src/UX/Kernel/main.cc";

void release_boot_memory();

extern u64 g_ux_boot_arg;

void ux_main();

void start_zero_thread()
{
    PThread *t = PThread::create(4, 0, 0);
    if (t->init() != 0) {
        UX_FATAL(main_cc, 76, "couldn't create the zero thread\n");
        return;
    }
    t->set_entry((u64)ux_main, 0);
    t->start();
}

void ux_idle()
{
    release_boot_memory();
    start_idle_timer();
    start_debug_timer();
    for (;;) {
        u32 s = g_ux_lock.lock();
        u64 now = get_timebase();
        ux_timer *t;
        while ((t = ux_timer::first()) != 0 && now > t->deadline())
            t->cancel();
        g_ux_lock.unlock(s);
        bool due = t->arm();
        s = g_ux_lock.lock();
        if (due)
            t->cancel();
        g_ux_lock.unlock(s);
    }
}

void ux_reaper()
{
    for (;;) {
        PThread *t = PThread::next_dead();
        u32 rc = t->m_relay.wait();
        u32 s = g_ux_lock.lock();
        Process *p = t->m_process;
        if (rc != 0) {
            UX_ERROR(main_cc, 390, "Someone terminated or interrupted me (%d)\n", rc);
            UX_ERROR(main_cc, 391, "There should be leaked resources.\n");
            continue;
        }
        if (p == 0)
            delete t;
        else
            p->destroy();
        g_ux_lock.unlock(s);
    }
}

int host_file_type(u64 dev, u64 file)
{
    u64 mode;
    if ((int)kernel_dbgcard_get(1, dev, file, 1, 11, &mode) != 0)
        return 0;
    switch (mode & 0xF000) {
    case 0x4000:
        return 2;
    case 0x8000:
        return 1;
    }
    return 0;
}

int host_write(u64 dev, u64 file, u64 offset, u64 len, u64 buf)
{
    int rc = len;
    u64 addr = buf;
    u64 left = len;
    while ((int)left > 0) {
        u64 done;
        if ((int)kernel_dbgcard_write(1, dev, file, 1, offset, addr, left, &done) != 0) {
            rc = -1;
            break;
        }
        left -= done;
        addr += done;
        offset += done;
    }
    return rc;
}

int host_read(u64 dev, u64 file, u64 offset, u64 len, u64 buf)
{
    int rc = len;
    u64 addr = buf;
    u64 left = len;
    while (left != 0) {
        u64 done;
        if ((int)kernel_dbgcard_read(1, dev, file, 1, offset, addr, left, &done) != 0) {
            rc = 0;
            break;
        }
        left -= done;
        addr += done;
        offset += done;
    }
    return rc;
}

u64 host_file_size(u64 dev, u64 file)
{
    u64 size;
    if ((int)kernel_dbgcard_get(1, dev, file, 1, 3, &size) != 0)
        return 0;
    return size;
}

u64 ux_boot_arg()
{
    return g_ux_boot_arg;
}

void boot_zero_thread()
{
    start_zero_thread();
}

static const char mfs_cc[] = "../src/UX/file_system/mfs/mfs.cc";

struct mfs_entry {
    u32 file_name_offset;
    u32 file_offset;
    u32 file_size;
};
struct mfs_image {
    u32 num_of_files;
    u32 files_offset;
    mfs_entry files[1];
};

class mfs_root {
public:
    __attribute__((used)) mfs_root()
        : m_image(0), m_root("mfs_root", 0)
    {
        g_ux_boot_arg = (u64)this;
    }

    mfs_image *m_image;
    ramdisk_dir m_root;
};
extern u64 g_mfs_root[];

static inline mfs_root *boot_root()
{
    return (mfs_root *)g_ux_boot_arg;
}

int mfs_mount(void *p, u64 size)
{
    mfs_image *img = (mfs_image *)p;
    new (g_mfs_root) mfs_root;
    char *base = (char *)img;
    char *end = base + size;
    boot_root()->m_image = img;
    if (base + img->files_offset > end) {
        UX_FATAL(mfs_cc, 56, "invalid image file (invalid files_offset) ?\n");
        return 4;
    }
    int rc = 0;
    if (img->num_of_files == 0)
        return rc;
    u64 table = (u64)img->num_of_files * 12 + 8;
    u32 prev_name = 0, prev_offset = 0, prev_size = 0;
    u32 i = 0;
    for (;;) {
        mfs_entry *e = &img->files[i];
        e->file_name_offset += table;
        e->file_offset += boot_root()->m_image->files_offset;
        char *name = base + e->file_name_offset;
        if (end < name) {
            UX_FATAL(mfs_cc, 85, "invalid file_name_offset %d (or num_of_files, files_offset)\n", i);
            return 4;
        }
        char *data = base + e->file_offset;
        if (end < data || data + e->file_size > end) {
            UX_FATAL(mfs_cc, 92, "invalid file_offset %d (or num_of_files, files_offset)\n", i);
            return 4;
        }
        if (prev_name != 0 && name[-1] != 0) {
            UX_FATAL(mfs_cc, 99, "%d: missing a terminating null of the last file name\n", i);
            return 4;
        }
        if (prev_offset != 0 && prev_size != 0 &&
            ((prev_offset + prev_size + 3) & ~3U) != e->file_offset) {
            UX_FATAL(mfs_cc, 110, "%d: file_offset doesn't match the end of the last file\n", i);
            return 4;
        }
        ramdisk_file *f = new (std::nothrow) ramdisk_file(name, e->file_size,
                                                          (int *)(base + e->file_offset));
        if (f == 0)
            return 13;
        rc = fs_node_status(f);
        if (rc != 0)
            return rc;
        rc = boot_root()->m_root.add(f);
        if (rc != 0) {
            delete f;
            return rc;
        }
        i++;
        prev_size = e->file_size;
        prev_name = e->file_name_offset;
        prev_offset = e->file_offset;
        if (i >= boot_root()->m_image->num_of_files)
            break;
    }
    if (i != 0 && base[boot_root()->m_image->files_offset - 1] != 0) {
        UX_FATAL(mfs_cc, 150, "%d: missing a terminating null of the last file name\n", i);
        return 4;
    }
    return rc;
}

struct irq_table {
    irq_table();
    char m_slots[1024];
};
int stdlc_init();
int port10_hooks_init();
void init_signal_defaults();
void ux_reaper();
int ux_file_system_start();
void syscall_table_static_init();
void fs_core_static_init();

u8 g_pme_profile_time;
extern u64 g_user_stack_size;
extern u64 g_user_stack_base;
extern const char *g_initial_program;
Process *g_terminator;
PThread *g_reaper;

void ux_main()
{
    irq_table *irqs = new (std::nothrow) irq_table;
    (void)irqs;
    stdlc_init();
    port10_hooks_init();
    syscall_table_static_init();
    init_signal_defaults();
    new (std::nothrow) vuart_dispatcher;

    u64 v = 0;
    if (loader_param_get(loader_params(), "pme.profile.time", &v) != 0 && v != 0)
        g_pme_profile_time = 1;
    v = 0;
    if (loader_param_get(loader_params(), "pme.profile.counting", &v) != 0 && v != 0)
        g_ux_verbose = 1;
    processes_init();
    fs_core_static_init();
    int rc = ux_file_system_start();
    if (rc != 0) {
        UX_FATAL(main_cc, 139, "couldn't start ux_file_system (%d)\n", rc);
        return;
    }

    g_terminator = Process::create(0, 0);
    g_reaper = PThread::create(4, 0, 0);
    if (g_reaper->init() != 0) {
        UX_FATAL(main_cc, 152, "couldn't create the terminator process\n");
        return;
    }
    g_reaper->setBasePriority(9, 0);
    g_reaper->set_entry((u64)ux_reaper, 0);
    g_reaper->start();

    fs_node *node = 0;
    const char *path = g_initial_program;
    if (fs_core::instance()->namei(path, &node, 0) != 0 || node == 0) {
        UX_FATAL(main_cc, 170, "couldn't locate the initial user program\n");
        return;
    }
    if (((fs_file *)node)->open() != 0) {
        UX_FATAL(main_cc, 181, "couldn't open the initial user program file\n");
        return;
    }
    Process *proc = Process::create(g_terminator, 1);
    if (proc == 0) {
        UX_FATAL(main_cc, 190, "couldn't create the initial process\n");
        return;
    }
    rc = proc->m_loader->prepare((fs_file *)node);
    if (rc != 0) {
        UX_FATAL(main_cc, 198, "couldn't prepare loader for the initial user program... (%d)\n", rc);
        proc->destroy();
        return;
    }
    AddressProtectionDomain *apd = proc->m_vm;
    u64 brk = 0, start = 0;
    int pages = 0;
    rc = proc->m_loader->load(apd, &brk, &start, &pages);
    if (rc != 0) {
        UX_FATAL(main_cc, 213, "couldn't load the initial user program... (%d)\n", rc);
        proc->destroy();
        return;
    }
    proc->set_exec_info(brk);
    proc->m_858 = start;
    if (proc->m_stats != 0)
        proc->m_stats->pad0 += pages;

    PThread *t = PThread::create(4, 0, 1);
    if (t->init() != 0) {
        UX_FATAL(main_cc, 229, "couldn't create the initial thread\n");
        proc->destroy();
        return;
    }
    if (proc->m_stats != 0)
        proc->m_stats->pad0 += 4;
    proc->attach_thread(t);
    if (!t->attach(apd)) {
        UX_FATAL(main_cc, 238, "couldn't set up user stack\n");
        proc->destroy();
        return;
    }
    if (proc->m_stats != 0)
        proc->m_stats->pad0 += 3;

    const char *name = node->m_name;
    char *k = (char *)(g_user_stack_size + t->m_user_stack);
    char *ktop = k - 16;
    char *utop = (char *)(g_user_stack_size + g_user_stack_base) - 16;
    *(u64 *)(k - 24) = 0;
    memcpy_stub(k - 32, name, ux_strlen(name));
    char *argv = utop - (ktop - (k - 48));
    *(u64 *)(k - 88) = (u64)(argv - 8);
    *(u64 *)(k - 48) = (u64)(utop - (ktop - (k - 32)));
    *(u64 *)(k - 64) = 1;
    *(u64 *)(k - 72) = (u64)argv;
    *(u64 *)(k - 40) = 0;
    *(u64 *)(k - 56) = 0;
    *(u64 *)(k - 80) = 0;
    *(u64 *)(k - 96) = 0;
    u64 entry = proc->m_loader->entry();
    u64 *fn = (u64 *)proc->translate(entry);
    if (entry == 0 || fn == 0) {
        UX_FATAL(main_cc, 298, "couldn't get the entry point of the initial user program\n");
        proc->destroy();
        return;
    }
    t->set_entry(*fn, ktop - (k - 64));
    t->start();
    ux_idle();
}
