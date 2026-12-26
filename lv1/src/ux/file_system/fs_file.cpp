#define FS_FILE_CONTROL_ARGS
#include "ux_fs.h"

int fs_file::open()
{
    m_open_count++;
    return 0;
}

int fs_file::close(bool *)
{
    m_open_count--;
    return 0;
}

int fs_file::map(u64, u64, int, int, u64 *)
{
    return -20;
}

int fs_file::control(u64, u64, u64, u64, u64, u64, u64)
{
    return -20;
}

bool fs_file::readable()
{
    return true;
}

bool fs_file::writable()
{
    return true;
}

bool fs_file::has_exception()
{
    return false;
}

int fs_file::wait(select_waiter *, int)
{
    return -20;
}

void fs_file::wake(int)
{
}

bool fs_file::can_map()
{
    return false;
}

u32 fs_file::get_owner()
{
    return *m_owner;
}

void fs_file::orphan()
{
    fs_node::orphan();
}

fs_file::~fs_file()
{
    if (m_parent != 0) {
        m_parent->remove(this);
        m_parent = 0;
    }
}

fs_file::fs_file(const char *name, u64 io_max, int *owner, int mode)
    : fs_node(name, io_max, mode)
{
    m_owner = owner;
}
