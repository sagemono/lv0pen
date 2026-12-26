#define UX_UTILS_UNIT
#include "ux_fs.h"
#include "ux_fs_core.h"

void *memcpy_stub(void *d, const void *s, unsigned long n);

bool ux_path_valid(const char *path);

static char s_path[512];

int sys_access(u64 upath)
{
    int rc = -256;
    Process *p = current_pthread()->m_process;
    if (p->copy_user(upath, s_path, 512, 1, 0, 0) == 0) {
        rc = -7;
        if (ux_path_valid(s_path)) {
            fs_node *n = 0;
            int r = fs_core::instance()->namei(s_path, &n, 0);
            bool failed = __builtin_expect(r != 0, 1);
            bool fail = failed;
            if (fail) {
                rc = r;
            } else {
                rc = n->get_type();
                if (rc == 1)
                    rc = r;
                else if (rc == 14)
                    rc = -37;
                else if (rc == 0)
                    delete n;
            }
        }
    }
    return rc;
}

int ux_lowest_bit(u64 x)
{
    return 63 - __builtin_clzl(x & -x);
}

char *ux_strnchr(const char *s, int c, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned char ch = s[i];
        if (ch == c || ch == 0)
            return (char *)&s[i];
    }
    return 0;
}

bool ux_path_valid(const char *path)
{
    for (int i = 0; i < 512; i++)
        if (path[i] == 0)
            return true;
    return false;
}

static char s_number[65];

char *ux_ultoa(u64 value, int base)
{
    static const char digits[] = "0123456789abcdef";

    int i = 63;
    s_number[64] = 0;
    if (value == 0) {
        s_number[i] = '0';
    } else {
        s_number[i] = digits[value % base];
        value /= base;
        for (int n = 63; value != 0; ) {
            i--;
            s_number[i] = digits[value % base];
            value /= base;
            if (--n == 0)
                break;
        }
    }
    return &s_number[i];
}

void ux_strlcat(char *d, const char *s, unsigned long n)
{
    unsigned long i = 0;
    while (i < n && d[i] != 0)
        i++;
    if (i < n) {
        memcpy_stub(d + i, s, n - i);
        d[n - 1] = 0;
    }
}
