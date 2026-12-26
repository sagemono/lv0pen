#define FS_FILE_CONTROL_ARGS
#include "ux_storage_region.h"

int storage_file::read(u64, u64, u64, u64 *)
{
    return -20;
}

int storage_file::write(u64, u64, u64, u64 *)
{
    return -20;
}

int storage_file::control(u64 cmd, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6)
{
    if (!can_control(cmd))
        return -11;
    return m_control[cmd](this, cmd, a1, a2, a3, a4, a5, a6);
}

void storage_file::pread(void *, u64, u64)
{
}

int storage_file::close(bool *destroy)
{
    m_process = 0;
    return fs_file::close(destroy);
}

int storage_file::open()
{
    if (m_open_count != 0)
        return -31;
    m_process = current_pthread()->m_process;
    return fs_file::open();
}

storage_file::~storage_file()
{
}

storage_file::storage_file(const char *name, u64 io_max)
    : fs_file(name, io_max, 0, 0)
{
    m_process = 0;
    memset_stub(m_control, 0, sizeof m_control);
}
