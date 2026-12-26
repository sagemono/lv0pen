#include "ux_fs.h"

static const u8 compare_width[16] = { 0, 1, 2, 2, 4, 4, 4, 4, 0, 0, 0, 0, 0, 4, 0, 0 };

int fs_node::get_type()
{
    return 14;
}

void fs_node::orphan()
{
    m_orphaned = 1;
}

bool fs_node::name_is(const char *name)
{
    u64 len = ux_string_length(name);
    if (m_name_len == 0 || len != m_name_len)
        return false;
    const char *a = m_name;
    const char *b = name;
    for (u64 w = 8; len != 0 && w != 0; a += w, b += w) {
        if (len < w)
            w = compare_width[len];
        switch (w) {
        case 1:
            if (*(const u8 *)a != *(const u8 *)b)
                return false;
            break;
        case 2:
            if (*(const u16 *)a != *(const u16 *)b)
                return false;
            break;
        case 4:
            if (*(const u32 *)a != *(const u32 *)b)
                return false;
            break;
        case 8:
            if (*(const u64 *)a != *(const u64 *)b)
                return false;
            break;
        }
        len -= w;
    }
    return true;
}

fs_node::~fs_node()
{
}

fs_node::fs_node(const char *name, u64 io_max, int mode)
{
    m_io_max = io_max;
    m_mode = mode;
    m_links = 1;
    m_prev = this;
    m_next = this;
    m_error = 0;
    m_open_count = 0;
    m_parent = 0;
    m_name_len = 0;
    m_orphaned = 0;
    m_248 = 0;
    m_249 = 0;
    if (name != 0) {
        m_name_len = ux_string_length(name);
        if (m_name_len > 255)
            m_name_len = 255;
        ux_memcpy(m_name, name, m_name_len);
        m_name[m_name_len] = 0;
    } else {
        m_name[0] = 0;
    }
    memset_stub(m_path, 0, sizeof m_path);
}

void fs_node::set_parent(fs_dir *d)
{
    const char *parent = d->m_path;
    if (d != 0) {
        m_path[0] = 0;
        if (parent[0] == 0) {
            ux_strlcat(m_path, m_name, sizeof m_path);
        } else {
            ux_strlcat(m_path, parent, sizeof m_path);
            ux_strlcat(m_path, "/", sizeof m_path);
            ux_strlcat(m_path, m_name, sizeof m_path);
        }
    }
    m_parent = d;
}
