#define FS_DIRECTORY_UNLINK
#include "ux_fs.h"

enum { FS_DIR_MAX_ENTRIES = 64 };

static inline fs_node *node_of(fs_link *l)
{
    return static_cast<fs_node *>(l);
}

int fs_dir::mount(fs_node *d)
{
    if ((d->m_mode & 1) == 0)
        return -6;
    m_mounted = (u64)d;
    d->m_parent = this;
    return 0;
}

int fs_dir::open()
{
    return 0;
}

void fs_dir::close()
{
}

inline void fs_dir::split_path(const char *path, char *name)
{
    long len = ux_strnchr(path, '/', 256) - path;
    memcpy_stub(name, path, len);
    name[len] = 0;
}

void (fs_dir::*const fs_dir_split_path)(const char *, char *) __attribute__((used)) = &fs_dir::split_path;

fs_dir::fs_dir(const char *name, u64 io_max, int mode)
    : fs_node(name, io_max, mode), m_entries(0, 0, 0), m_orphans(0, 0, 0)
{
    m_count = 0;
    m_mounted = 0;
    fs_node *h = &m_entries;
    h->m_prev = h;
    h->m_next = h;
}

fs_dir::~fs_dir()
{
    for (fs_node *n = node_of(m_entries.m_next); n != &m_entries; ) {
        fs_object *d = n;
        n = node_of(n->m_next);
        delete d;
    }
    if (m_parent != 0) {
        m_parent->remove(this);
        m_parent = 0;
    }
}

void fs_dir::orphan()
{
    fs_node *head = &m_entries;
    fs_link *n = head->m_next;
    if (n != head) {
        do {
            node_of(n)->orphan();
            remove(node_of(n));
            n = head->m_next;
        } while (n != head);
    }
    fs_node::orphan();
}

void fs_dir::remove(fs_node *n)
{
    fs_node *e;
    for (e = node_of(m_entries.m_next); e != &m_entries; e = node_of(e->m_next))
        if (e == n)
            break;
    if (e == &m_entries)
        return;
    n->unlink_entry();
    n->set_parent(0);
    if (n->m_orphaned) {
        fs_node *o = &m_orphans;
        n->m_next = o;
        fs_link *last = o->m_prev;
        n->m_prev = last;
        o->m_prev = n;
        last->m_next = n;
    }
    m_count--;
}

int fs_dir::lookup(const char *path, fs_node **out, int)
{
    char name[256];
    split_path(path, name);
    *out = 0;
    fs_node *head = &m_entries;
    for (fs_link *l = head->m_next; l != head; l = l->m_next) {
        fs_node *n = node_of(l);
        if (!n->name_is(name))
            continue;
        *out = n;
        if ((n->m_mode & 1) != 0) {
            u64 m = static_cast<fs_dir *>(n)->m_mounted;
            if (m != 0)
                *out = (fs_node *)m;
        }
        if (head->m_next != l) {
            n->unlink_entry();
            fs_link *first = head->m_next;
            n->m_next = first;
            n->m_prev = head;
            head->m_next = n;
            first->m_prev = n;
        }
        return 0;
    }
    return -3;
}

inline bool fs_dir::purge()
{
    for (fs_node *n = node_of(m_orphans.m_next); n != &m_orphans; ) {
        fs_node *next = node_of(n->m_next);
        if ((n->m_mode & 1) != 0) {
            if (static_cast<fs_dir *>(n)->purge()) {
                n->unlink_entry();
                delete n;
            }
        } else if (n->m_open_count == 0) {
            n->unlink_entry();
            delete n;
        }
        n = next;
    }
    return m_orphans.m_next == &m_orphans;
}

bool (fs_dir::*const fs_dir_purge)() __attribute__((used)) = &fs_dir::purge;

int fs_dir::add(fs_node *n)
{
    purge();
    u64 count = m_count;
    if (count == FS_DIR_MAX_ENTRIES)
        return 13;
    fs_node *head = &m_entries;
    fs_link *first = head->m_next;
    if (first != head) {
        fs_node *e = node_of(first);
        do {
            if (e->m_name_len == n->m_name_len && e->name_is(n->m_name))
                return 11;
            e = node_of(e->m_next);
        } while (e != head);
        count = m_count;
        first = head->m_next;
    }
    n->m_next = first;
    n->m_prev = &m_entries;
    m_count = count + 1;
    head->m_next = n;
    first->m_prev = n;
    n->set_parent(this);
    return 0;
}
