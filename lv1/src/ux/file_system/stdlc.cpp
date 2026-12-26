#include "ux_fs.h"
#include "ux_event_handler.h"
#include "pmpi.h"

#define STDLC_FILE "../src/UX/file_system/console/stdlc.cc"

fs_dir *g_stdlc_root;
static char g_stdlc_path[512];

fs_dir *get_stdlc_root()
{
    return g_stdlc_root;
}

class console_file : public fs_file {
public:
    console_file(const char *name, u64 channel);
    virtual ~console_file();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual bool readable();
    virtual bool writable();
    virtual bool has_exception();
    virtual int wait(select_waiter *w, int kind);
    virtual void wake(int kind);
    virtual void pread(void *buf, u64 offset, u64 size);

    u64 m_channel;
    fs_node *m_handler;
    select_waiter *m_waiter;
};

void console_file::pread(void *, u64, u64)
{
}

bool console_file::writable()
{
    return true;
}

bool console_file::has_exception()
{
    return false;
}

bool console_file::readable()
{
    return kernel_console_has_input(m_channel);
}

void console_file::wake(int kind)
{
    if (m_waiter != 0) {
        m_waiter->notify(this, kind);
        m_waiter = 0;
    }
}

int console_file::wait(select_waiter *w, int kind)
{
    m_waiter = w;
    return w->sleep();
}

console_file::~console_file()
{
    if (m_error == 0)
        m_error = kernel_destroy_logical_console(m_channel);
    if (m_handler != 0)
        delete m_handler;
}

int console_file::write(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 len = m_io_max;
    if (len > size)
        len = size;
    u64 total = 0;
    if (len != 0) {
        u64 page = g_page_size;
        for (;;) {
            u64 k = p->translate(addr);
            u64 chunk = ((addr + page) & -page) - addr;
            if (k == 0) {
                if (total == 0)
                    return -256;
                break;
            }
            u64 n = 0;
            if (chunk > len - total)
                chunk = len - total;
            if ((int)kernel_console_write(m_channel, chunk, (const void *)k, &n) != 0)
                break;
            addr += n;
            if (n == 0)
                break;
            total += n;
            if (len <= total)
                break;
        }
    }
    *done = total;
    return 0;
}

int console_file::read(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 len = m_io_max;
    if (len > size)
        len = size;
    u64 n = 0;
    if (len == 0) {
        *done = len;
        return -1;
    }
    u64 page = g_page_size;
    u64 total = 0;
    for (;;) {
        u64 k = p->translate(addr);
        if (k == 0) {
            if (total == 0)
                return -256;
            *done = total;
            return 0;
        }
        u64 chunk = ((addr + page) & -page) - addr;
        n = 0;
        if (chunk > len - total)
            chunk = len - total;
        int rc = kernel_console_read(m_channel, chunk, (void *)k, &n);
        if (rc == -10) {
            select_waiter *w = new (std::nothrow) select_waiter(
                reinterpret_cast<class PThread *>(current_pthread()));
            if (select_waiter_status(w) != 0)
                return -18;
            int r = wait(w, 0);
            if (w)
                delete w;
            if (r != 0) {
                m_waiter = 0;
                if (r != 2)
                    UX_ERROR(STDLC_FILE, 171, "something happens during wait()\n");
                return -13;
            }
        } else if (rc != 0) {
            break;
        } else {
            total += n;
            addr += n;
        }
        if (n != 0 || len <= total)
            break;
    }
    *done = total;
    return total != 0 ? 0 : -1;
}

class console_input_handler : public ux_event_handler {
public:
    console_input_handler(console_file *f);
    virtual ~console_input_handler() { }
    virtual void handle();

    console_file *m_file;
};

void console_input_handler::handle()
{
    m_file->wake(0);
}

class stdlc_dir : public fs_dir {
public:
    stdlc_dir(const char *name, u64 io_max);
    virtual ~stdlc_dir() { }
    virtual int add(fs_node *n);
    virtual int lookup(const char *path, fs_node **out, int flags);
    virtual int open();
    virtual void close();
};

class path_file : public fs_file {
public:
    path_file(const char *name, u64 size, int *owner);
    virtual ~path_file();
    virtual u32 get_owner();
    virtual int open();
    virtual int close(bool *destroy);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);
};

int stdlc_dir::open()
{
    m_open_count++;
    if (m_parent != 0)
        m_parent->open();
    return 1;
}

stdlc_dir::stdlc_dir(const char *name, u64 io_max)
    : fs_dir(name, io_max, 2049)
{
}

int stdlc_dir::add(fs_node *n)
{
    if (m_count > 63) {
        for (fs_node *e = m_entries.m_prev; &m_entries != e; ) {
            fs_node *next = e->m_prev;
            if (e->m_open_count == 0)
                delete e;
            e = next;
        }
    }
    if (m_count > 63)
        return 13;
    return fs_dir::add(n);
}

void stdlc_dir::close()
{
    m_open_count--;
    if (m_parent != 0)
        m_parent->close();
}

int stdlc_dir::lookup(const char *path, fs_node **out, int flags)
{
    char name[256];
    split_path(path, name);
    char *full = g_stdlc_path;
    full[0] = 0;
    if (m_path[0] != 0) {
        ux_strlcat(full, m_path, 512);
        ux_strlcat(full, "/", 512);
    }
    ux_strlcat(full, name, 512);
    int type = host_file_type((u64)full, ux_strlen(full));
    int rc;
    if (flags & 0x40) {
        if (flags & 0x80) {
            rc = -29;
            if (type != 0)
                return rc;
        }
    } else {
        rc = -3;
        if (type == 0)
            return rc;
    }
    rc = 0;
    if (fs_dir::lookup(name, out, flags) != -3)
        return rc;
    switch (type) {
    case 0:
    case 1: {
        u64 size = host_file_size((u64)full, ux_strlen(full));
        *out = new (std::nothrow) path_file(name, size, 0);
        break;
    }
    case 2:
        *out = new (std::nothrow) stdlc_dir(name, 0);
        break;
    }
    rc = fs_node_status(*out);
    if (rc != 0)
        return rc;
    rc = add(*out);
    if (rc != 0 && *out != 0)
        delete *out;
    return rc;
}

u32 path_file::get_owner()
{
    u32 owner = 0;
    pread(&owner, 0, 4);
    return owner;
}

void path_file::pread(void *buf, u64 offset, u64 size)
{
    host_read((u64)m_path, ux_strlen(m_path), offset, size, (u64)buf);
}

int path_file::close(bool *)
{
    if (m_parent != 0)
        m_parent->close();
    return fs_file::close(0);
}

path_file::~path_file()
{
}

path_file::path_file(const char *name, u64 size, int *owner)
    : fs_file(name, size, owner, 2048)
{
}

int path_file::open()
{
    if (m_parent != 0)
        m_parent->open();
    return fs_file::open();
}

int path_file::read(u64 addr, u64 size, u64 offset, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 fsize = m_io_max;
    if (fsize <= offset) {
        *done = 0;
        return 0;
    }
    if (offset + size > fsize)
        size = fsize - offset;
    u64 total = 0;
    s64 got = 0;
    u64 buf = 0;
    while (total < size) {
        u64 len = p->contiguous(addr, size - total, &buf);
        u64 at = buf;
        if (at == 0) {
            got = total;
            if (total == 0)
                return -256;
            break;
        }
        int n = host_read((u64)m_path, ux_strlen(m_path), offset, len, at);
        offset += n;
        addr += n;
        if (n == 0) {
            got = total;
            break;
        }
        total += n;
        got = total;
    }
    *done = got;
    return 0;
}

int path_file::write(u64 addr, u64 size, u64 offset, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 total = 0;
    u64 buf = 0;
    while (total < size) {
        u64 len = p->contiguous(addr, size - total, &buf);
        if (buf == 0) {
            if (total == 0)
                return -256;
            break;
        }
        u64 n = host_write((u64)m_path, ux_strlen(m_path), offset, len, buf);
        addr += n;
        offset += n;
        if (n == 0)
            break;
        total += n;
    }
    *done = total;
    m_io_max = host_file_size((u64)m_path, ux_strlen(m_path));
    return 0;
}

u64 kernel_construct_console(u64 id, u64 port, u64 flags, u64 out_size, u64 in_size,
                             u64 out_outlet, u64 in_outlet);

int stdlc_init()
{
    console_file *f = new (std::nothrow) console_file("console", 10);
    g_stdlc_root = (fs_dir *)f;
    bool failed = fs_node_status(f) != 0;
    return !failed;
}

console_file::console_file(const char *name, u64 channel)
    : fs_file(name, 1024, 0, 0)
{
    m_channel = channel;
    m_handler = 0;
    m_waiter = 0;
    console_input_handler *h = new (std::nothrow) console_input_handler(this);
    m_handler = (fs_node *)h;
    m_error = irq_thread_status(h);
    if (m_error != 0) {
        m_handler = 0;
        return;
    }
    m_error = kernel_construct_console(m_channel, 0, 0, 1024, 1024, 0,
                                       ((console_input_handler *)m_handler)->m_outlet);
}

console_input_handler::console_input_handler(console_file *f)
    : ux_event_handler(0, 0)
{
    m_file = f;
    if (m_outlet != 0)
        m_status = 0;
}
