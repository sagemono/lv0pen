#define ADDRESS_SPACE_CTOR_INT
#include "ux_fs.h"
#include "ux_fs_core.h"
#include "ux_region_manager.h"

u8 set_dispatchable(u8 on);

#define EXEC_CC "../src/UX/SystemCalls/exec.cc"

class ux_loader {
public:
    ux_loader();
    int prepare(fs_node *file);
    int load(AddressProtectionDomain *apd, u64 *brk, u64 *info, long *pages);
    u64 entry();
    void destroy();

    fs_file *m_file;
};

bool path_fits(const char *path);

extern u64 g_user_stack_size;
extern u64 g_user_stack_base;
extern u8 g_exec_verbose;

static char s_path[512];

int copy_user_string(u64 uaddr, char *buf, u64 total)
{
    Process *p = current_pthread()->m_process;
    s64 page = g_page_size;
    for (;;) {
        u64 k = p->translate(uaddr);
        if (k == 0)
            return -256;
        u64 n = ((k + page) & -page) - k;
        total += n;
        uaddr += n;
        buf[n] = 0;
        ux_strncpy(buf, (const char *)k, n);
        u64 len = ux_strlen(buf);
        buf += n;
        if (n > len)
            return 0;
        if (__builtin_expect(total > 0x1000, 0))
            return -34;
    }
}

int sys_exec(u64 upath, u64 uargv)
{
    core_status st(0, 0);
    u64 brk = 0;
    long pages = 0;
    u64 info = 0;
    PThread *self = current_pthread();
    Process *p = self->m_process;
    fs_node *node = 0;
    fs_file *file = 0;
    vm_region_manager *regions = 0;
    ux_loader *loader = 0;
    AddressSpace *as = 0;
    AddressProtectionDomain *apd = 0;
    PThread *t = 0;
    int rc;

    rc = -256;
    if (p->copy_user(upath, s_path, 512, 1, 0, 0) != 0)
        goto out;
    rc = -7;
    if (!path_fits(s_path))
        goto out;
    rc = fs_core::instance()->namei(s_path, &node, 0);
    if (rc != 0)
        goto out;
    if (node->m_mode != 0x600 && node->m_mode != 0x700) {
        rc = -8;
        if (node->m_mode != 0x800)
            goto out;
    }
    file = static_cast<fs_file *>(node);
    rc = -9;
    if (file->open() != 0)
        goto out;

    regions = new (std::nothrow) vm_region_manager(0xA0000000UL, 0x10000000);
    if (regions == 0)
        goto close_file;
    regions->init();
    loader = new (std::nothrow) ux_loader;
    if (loader == 0)
        goto close_file;
    rc = loader->prepare(file);
    if (rc != 0) {
        if (rc != 6)
            UX_ERROR(EXEC_CC, 194, "couldn't prepare loader for exec user program... (%d)\n", rc);
        rc = -16;
        goto close_file;
    }
    rc = -9;
    as = new (std::nothrow) AddressSpace(0);
    if (as == 0)
        goto close_file;
    apd = new (std::nothrow) AddressProtectionDomain(0);
    if (apd == 0)
        goto free_space;
    if (apd->attachAddressSpace(as) != 0)
        goto free_domain;
    rc = loader->load(apd, &brk, &info, &pages);
    if (rc != 0) {
        rc = -9;
        goto free_domain;
    }
    t = PThread::create(4, 0, 1);
    if (t->init() != 0) {
        rc = -9;
        goto free_domain;
    }
    if (!t->attach(apd)) {
        rc = -9;
        goto free_thread;
    }

    {
        char *args = ((char *)t->m_user_stack);
        long argc = 0;
        u64 total = 0;
        u64 *uarg;
        for (;;) {
            uarg = (u64 *)p->translate(uargv);
            if (uarg == 0 || *uarg == 0)
                break;
            rc = copy_user_string(*uarg, args, total);
            if (rc < 0)
                break;
            u64 len = ux_strlen(args);
            if (len != 0) {
                total += len + 1;
                args += len + 1;
                if (total > 0x1000)
                    break;
                argc++;
            }
            uargv += 8;
        }
        if (uargv != 0 && uarg == 0) {
            rc = -256;
            goto free_thread;
        }
        if (rc != 0)
            goto free_thread;
        if (total > 0x1000) {
            rc = -34;
            goto free_thread;
        }

        u64 size = (total + 7) & ~7UL;
        char *top = ((char *)t->m_user_stack) + g_user_stack_size - 16;
        char *strings = top - size;
        u64 utop = g_user_stack_size + g_user_stack_base - 16;
        u64 *argv = (u64 *)(strings - argc * 8 - 8);
        memcpy_stub(strings, ((char *)t->m_user_stack), size);
        long i = 0;
        if (argc > 0) {
            char *start = strings;
            for (char *c = strings; c < top; ) {
                if (*c++ == 0) {
                    argv[i++] = utop - (top - start);
                    start = c;
                }
                if (i >= argc)
                    break;
            }
        }
        argv[i] = 0;
        u64 *frame = (u64 *)(((u64)argv - 1) & ~15UL);
        frame[-5] = utop - (top - (char *)(argv - 1));
        frame[-2] = argc;
        frame[-3] = utop - (top - (char *)argv);
        frame[-4] = 0;
        frame[-6] = 0;
        u64 *desc = (u64 *)as->translate(loader->entry(), &st);
        if (desc == (u64 *)-1) {
            rc = -11;
            goto free_thread;
        }
        t->set_entry(*desc, top - (char *)(frame - 2));
    }

    p->detach_thread();
    {
        int err = p->release_address_space();
        if (g_exec_verbose && p->m_stats != 0 && (u64)p->m_stats->pad0 > 8)
            UX_INFO(EXEC_CC, 433, "pid = %d, after cleanup static = %d\n", p->m_pid,
                    p->m_stats != 0 ? p->m_stats->pad0 : 0);
        if (err != 0)
            UX_FATAL(EXEC_CC, 442, "couldn't cleanup AddressSpace (%d)\n", err);
    }
    p->set_address_space(apd, regions);
    p->set_exec_info(brk);
    p->m_858 = info;
    if (p->m_stats != 0)
        p->m_stats->pad0 += pages;
    {
        ux_loader *old = p->set_loader(loader);
        p->attach_thread(t);
        p->reset_handlers();
        t->start();
        old->m_file->close(0);
        old->destroy();
    }
    set_dispatchable(0);
    self->terminate();
    g_dead_threads.send((u64)self);
    goto out;

free_thread:
    if (t != 0)
        delete t;
free_domain:
    if (apd->getAddressSpace() != 0 && apd->detachAddressSpace(&st) != as) {
        UX_FATAL(EXEC_CC, 493, "fail detachAddressSpace (multiple errors occured)(%d)\n", st.code());
    }
    delete apd;
free_space:
    if (as != 0)
        delete as;
close_file:
    if (file != 0)
        file->close(0);
    if (loader != 0)
        loader->destroy();
    if (regions != 0)
        delete regions;
out:
    return rc;
}
