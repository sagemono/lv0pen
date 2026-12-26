#ifndef LV1_UX_FS_H
#define LV1_UX_FS_H

#include "ux_runtime.h"
#include "ux_process.h"
#include "cellos_std.h"
#include "ux_pthread.h"
#include "ux_fs_core.h"

class fs_node;
class select_waiter;

class fs_dir;

#ifdef FS_DIRECTORY_UNLINK
class fs_link : public fs_object {
public:
    fs_link *m_prev;
    fs_link *m_next;
};
class fs_node : public fs_link {
#else
class fs_node : public fs_object {
#endif
public:
    fs_node(const char *name, u64 io_max, int mode);
    virtual ~fs_node();
    virtual int get_type();
    virtual void orphan();

    bool name_is(const char *name);
    void set_parent(fs_dir *d);

#ifdef FS_DIRECTORY_UNLINK
    void unlink_entry()
    {
        fs_link *prev = m_prev;
        fs_link *next = m_next;
        prev->m_next = next;
        next->m_prev = prev;
        m_next = this;
        m_prev = this;
    }
#else
    void unlink_entry()
    {
        m_prev->m_next = m_next;
        m_next->m_prev = m_prev;
        m_next = this;
        m_prev = this;
    }
#endif

#ifndef FS_DIRECTORY_UNLINK
    fs_node *m_prev;
    fs_node *m_next;
#endif
    int m_error;
    long m_open_count;
    u64 m_io_max;
    fs_dir *m_parent;
    char m_path[512];
    u8 m_orphaned;
    int m_mode;
    long m_links;
    u8 m_248;
    u8 m_249;
    char m_name[262];
    u64 m_name_len;
};

class fs_file : public fs_node {
public:
    fs_file(const char *name, u64 io_max, int *owner, int mode);
    virtual ~fs_file();
    virtual void orphan();
    virtual u32 get_owner();
    virtual int open();
    virtual int close(bool *destroy);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done) = 0;
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done) = 0;
    virtual bool can_map();
    virtual int map(u64 offset, u64 len, int prot, int flags, u64 *vaddr);
#ifdef FS_FILE_CONTROL_ARGS
    virtual int control(u64 cmd, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6);
#else
    virtual int control(u64 cmd, int arg);
#endif
    virtual bool readable();
    virtual bool writable();
    virtual bool has_exception();
    virtual int wait(select_waiter *w, int kind);
    virtual void wake(int kind);
    virtual void pread(void *buf, u64 offset, u64 size) = 0;

    int *m_owner;
};

class fs_dir : public fs_node {
public:
    fs_dir(const char *name, u64 io_max, int mode);
    virtual ~fs_dir();
    virtual void orphan();
    virtual int add(fs_node *n);
    virtual void remove(fs_node *n);
    virtual int lookup(const char *path, fs_node **out, int flags);
#ifdef UX_CWD_UNIT
    virtual bool open();
#else
    virtual int open();
#endif
    virtual void close();

    int mount(fs_node *d);
    void split_path(const char *path, char *name);
    bool purge();

    fs_node m_entries;
    fs_node m_orphans;
    u64 m_count;
#ifdef FS_DIRECTORY_UNLINK
    u64 m_mounted;
#else
    fs_node *m_mounted;
#endif
};

struct select_slot {
    fs_file *file;
    u8 kinds;
};

class select_waiter {
public:
    select_waiter(class PThread *thread);
    virtual ~select_waiter();

    void notify(fs_file *f, int kind);
    int collect(int nfds, u64 *r, u64 *w, u64 *e);
    int sleep();

    int m_status;
    class PThread *m_thread;
    u8 m_woken;
    u64 m_read;
    u64 m_write;
    u64 m_except;
    select_slot m_slots[64];
};

int select_waiter_status(select_waiter *w);

static inline PThread *current_pthread()
{
    return static_cast<PThread *>(current_thread());
}

unsigned long ux_strlen(const char *s);
#ifdef UX_UTILS_UNIT
void ux_strlcat(char *d, const char *s, unsigned long n);
#else
char *ux_strlcat(char *d, const char *s, unsigned long n);
#endif

#endif
