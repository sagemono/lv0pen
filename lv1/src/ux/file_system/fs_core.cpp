#define FS_OBJECT_DTOR_ATTR __attribute__((used))
#include "ux_fs.h"
#include "loader_param.h"
#include "pmpi_fs.h"

#define FS_CORE_CC "../src/UX/file_system/fs_core.cc"

class fs_buffer {
public:
    fs_buffer(u64 size) : m_size(size), m_data((char *)std::malloc(size)) { }
    virtual ~fs_buffer() __attribute__((used))
    {
        if (m_data != 0)
            std::free(m_data);
    }

    u64 m_size;
    char *m_data;
};

extern fs_core *g_fs_core;

fs_core *fs_core::instance()
{
    return g_fs_core;
}

struct fs_list_head : public fs_object {
    fs_object *m_prev;
    fs_object *m_next;
};

fs_core::fs_core()
{
    m_root = 0;
    fs_list_head *h = static_cast<fs_list_head *>(&m_head);
    h->m_prev = h;
    h->m_next = h;
    g_fs_core = this;
    fs_dir *root = new (std::nothrow) fs_dir("/", 0, 1);
    m_root = root;
    if (root == 0 || fs_node_status(root) != 0) {
        ux_printf("%s(%d)\nFATAL> ", FS_CORE_CC, 106);
        ux_printf("coudn't create the root directory of UX file system\n");
    }
    h->m_prev = h;
    h->m_next = h;
}

fs_core g_fs_core_object;

int fs_core::namei(const char *path, fs_node **out, int flags)
{
    fs_buffer buf(512);
    char *p = buf.m_data;
    if (p == 0)
        return -9;
    ux_strncpy(p, path, 512);
    p[511] = 0;
    if (*p == '/') {
        *out = m_root;
        p++;
    } else {
        Process *proc = current_pthread()->m_process;
        *out = reinterpret_cast<fs_node *>(proc->m_cwd);
    }
    for (;;) {
        fs_node *n = *out;
        if ((n->m_mode & 1) == 0) {
            *out = 0;
            return -6;
        }
        if (!fs_access(n, 1)) {
            *out = 0;
            return -8;
        }
        char *end = ux_strnchr(p, '/', 256);
        if (end == 0) {
            *out = 0;
            return -7;
        }
        int rc = static_cast<fs_dir *>(*out)->lookup(p, out, flags);
        if (__builtin_expect(rc == 1, 0))
            break;
        switch (rc) {
        case 0:
            break;
        case -32:
        case -3:
            *out = 0;
            return rc;
        case 13:
            *out = 0;
            return -9;
        case 9:
            *out = 0;
            return -35;
        case 2:
            *out = 0;
            return -13;
        default:
            UX_ERROR(FS_CORE_CC, 379, "unexpected: search_directory_entries result = %d\n", rc);
            *out = 0;
            return -35;
        }
        p = end;
        if (*p == '/')
            p++;
        if (*p == 0)
            break;
        if (*out == 0)
            return -3;
    }
    return *out != 0 ? 0 : -3;
}

bool fs_access(fs_node *, int)
{
    return true;
}

int fs_node_status(fs_node *n)
{
    if (n == 0)
        return 13;
    int rc = n->m_error;
    if (rc != 0)
        delete n;
    return rc;
}

class stdlc_dir : public fs_dir {
public:
    stdlc_dir(const char *name, u64 io_max);
    char m_rest[2584 - sizeof(fs_dir)];
};
class proc_dir : public fs_dir {
public:
    proc_dir(const char *name, u64 io_max);
    char m_rest[2592 - sizeof(fs_dir)];
};
class sc_vuart_file : public fs_node {
public:
    sc_vuart_file(const char *name, u64 size, u64 peer);
    char m_rest[912 - sizeof(fs_node)];
};
class cp_file : public fs_node {
public:
    cp_file(const char *name, int channel);
    char m_rest[960 - sizeof(fs_node)];
};
class io_mem_file : public fs_node {
public:
    io_mem_file(const char *name);
    char m_rest[880 - sizeof(fs_node)];
};
class lv1_net_file : public fs_node {
public:
    lv1_net_file(const char *name);
    char m_rest[968 - sizeof(fs_node)];
};
class sm_event_file : public fs_node {
public:
    sm_event_file(const char *name);
    char m_rest[864 - sizeof(fs_node)];
};

u64 ux_boot_arg();

char g_sc_name[512];

int ux_file_system_start()
{
    fs_dir *root = (fs_dir *)g_fs_core->m_root;
    int rc;
    fs_dir *std = new (std::nothrow) fs_dir("std", 0, 1);
    rc = fs_node_status(std);
    if (rc == 0)
        rc = root->add(std);
    if (rc != 0)
        return rc;

    fs_dir *rmt = std;
    u64 size = 0;
    void *image = find_boot_image(&size);
    if (image != 0) {
        rc = mfs_mount(image, size);
        if (rc != 0)
            return rc;
        std->mount((fs_node *)(ux_boot_arg() + 8));
        rmt = new (std::nothrow) fs_dir("rmt", 0, 1);
        if (fs_node_status(rmt) == 0)
            root->add(rmt);
    }
    stdlc_dir *dot = new (std::nothrow) stdlc_dir(".", 0);
    fs_node_status(dot);
    rmt->mount(dot);

    proc_dir *proc = new (std::nothrow) proc_dir("proc", 0);
    if (fs_node_status(proc) == 0)
        root->add(proc);
    fs_dir *dev = new (std::nothrow) fs_dir("dev", 0, 1);
    if (fs_node_status(dev) == 0)
        root->add(dev);

    for (u64 i = 0; i != 4; i++) {
        memset_stub(g_sc_name, 0, 512);
        ux_strlcat(g_sc_name, "sc", 512);
        ux_strlcat(g_sc_name, ux_ultoa(i, 10), 512);
        sc_vuart_file *f = new (std::nothrow) sc_vuart_file(g_sc_name, 4096, i);
        fs_node_status(f);
        dev->add(f);
    }
    cp_file *cp = new (std::nothrow) cp_file("cp0", 1);
    if (fs_node_status(cp) == 0)
        dev->add(cp);
    io_mem_file *io = new (std::nothrow) io_mem_file("ioif0");
    if (fs_node_status(io) == 0)
        dev->add(io);

    u64 storage = 0;
    loader_param_get(loader_params(), "sys.lv1.iosys.storage", &storage);
    if (storage == 1)
        storage_files_init();

    lv1_net_file *net = new (std::nothrow) lv1_net_file("net0");
    if (fs_node_status(net) == 0)
        dev->add(net);
    sm_event_file *log = new (std::nothrow) sm_event_file("hvlog0");
    rc = fs_node_status(log);
    if (rc != 0)
        return rc;
    dev->add(log);
    return 0;
}
