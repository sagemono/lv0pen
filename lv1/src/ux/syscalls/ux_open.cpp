#include "ux_fs.h"

extern char g_ux_path[512];

bool ux_path_valid(const char *path);
fs_dir *fs_root();
int fs_lookup(fs_dir *root, const char *path, fs_node **out, int flags);

int sys_open(u64 upath, int flags)
{
    Process *p = current_pthread()->m_process;
    char *path = g_ux_path;
    int rc = -256;
    if (__builtin_expect(p->copy_user(upath, path, 512, 1, 0, 0) == 0, 0)) {
        rc = -7;
        if (ux_path_valid(path)) {
            fs_node *n = 0;
            rc = fs_lookup(fs_root(), path, &n, flags);
            if (rc == 0) {
                fs_file *f = (fs_file *)n;
                rc = -4;
                if ((f->m_mode & 1) == 0) {
                    rc = f->open();
                    if (rc != 0) {
                        switch (rc) {
                        case -32:
                        case -31:
                            return rc;
                        case 13:
                            return -9;
                        }
                        UX_ERROR("../src/UX/SystemCalls/open.cc", 81,
                                 "unexpcted: open result = %d\n", rc);
                        return -32;
                    }
                    rc = p->add_file((fs_file *)f);
                    if (__builtin_expect(rc < 0, 0)) {
                        rc = -5;
                        f->close(0);
                    }
                }
            }
        }
    }
    return rc;
}
