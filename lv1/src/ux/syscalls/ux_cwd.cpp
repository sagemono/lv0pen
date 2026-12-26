#define UX_CWD_UNIT
#include "ux_fs.h"
#include "ux_fs_core.h"

extern char g_ux_path[512];

bool ux_path_valid(const char *path);

int do_chdir(u64 path)
{
    Process *p = current_pthread()->m_process;
    char *buf = g_ux_path;
    if (p->copy_user(path, buf, 512, 1, 0, 0) != 0)
        return -256;
    if (!ux_path_valid(buf))
        return -7;
    fs_node *n = 0;
    int rc = fs_core::instance()->namei(buf, &n, 0);
    if (rc != 0)
        return rc;
    if ((n->m_mode & 1) == 0)
        return -6;
    fs_dir *d = (fs_dir *)n;
    if (d->open() == 0)
        return -8;
    fs_dir *old = p->set_cwd((fs_dir *)d);
    old->close();
    return 0;
}

u64 do_getcwd(u64 addr, u64 size)
{
    if (size == 0)
        return -11;
    Process *p = current_pthread()->m_process;
    char *buf = g_ux_path;
    if (p->copy_user(addr, buf, size, 1, 0, 0) != 0)
        return -256;
    fs_node *cwd = (fs_node *)p->m_cwd;
    memset_stub(buf, 0, 512);
    ux_strlcat(buf, "/std", 512);
    if (cwd->m_path[0] != 0) {
        ux_strlcat(buf, "/", 512);
        ux_strlcat(buf, cwd->m_path, 512);
    }
    if (ux_strlen(buf) + 1 > size)
        return -33;
    p->copy_user(addr, buf, size, 1, 1, 0);
    return addr;
}
