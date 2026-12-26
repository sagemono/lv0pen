#include "heap.h"
#include "spin_lock.h"
#include "cellos_std.h"

struct lpar_repository_name {
    u64 id[4];

    lpar_repository_name(u64 a, u64 b, u64 c, u64 d)
    {
        u64 t[4] = { a, b, c, d };
        memcpy(id, t, sizeof id);
    }
};
struct lpar_repository_value {
    unsigned int lock;
    u64 data[2];

    lpar_repository_value() : lock(0) { memset(data, 0, sizeof data); }
};

u64 lpar_repository_get(u64 lpar, lpar_repository_name *n, lpar_repository_value *v,
                        int lock);
u64 get_lpar_auth_id(u64 lpar, u64 *auth_id);

static inline u32 be32(const unsigned char *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}
static inline u64 be64(const unsigned char *p)
{
    return (u64)p[0] << 56 | (u64)p[1] << 48 | (u64)p[2] << 40 | (u64)p[3] << 32
           | (u64)p[4] << 24 | (u64)p[5] << 16 | (u64)p[6] << 8 | p[7];
}

struct access_entry {
    unsigned char auth_id[8];
    unsigned char mask[8];
    unsigned char key[8];
    unsigned char permissions[8];
};

class access_table {
public:
    const unsigned char *m_data;
    u64 m_size;
    const unsigned char *m_sections[5];
    spin_lock m_lock;

    access_table() : m_data(0), m_size(0)
    {
        for (int i = 0; i < 5; i++)
            m_sections[i] = 0;
    }

    int set(const unsigned char *data, u64 size);
    int check(u64 lpar, u64 type, u64 key, u64 permissions);
};

static access_table *g_access_table;

int access_table::set(const unsigned char *data, u64 size)
{
    spin_lock::lock g(&m_lock);
    if (data == 0)
        return -25;
    if (be32(data) > 1)
        return -25;
    u64 total = be32(data + 4);
    if (total != size)
        return -25;
    const unsigned char *sections[5] = { 0, 0, 0, 0, 0 };
    u64 off = 16;
    u64 count = be64(data + 8);
    for (; count != 0; count--) {
        if (total < off + 16)
            return -25;
        const unsigned char *s = data + off;
        u64 type = be64(s);
        if (type - 1 > 3)
            return -25;
        sections[type] = s;
        off += be64(s + 8) + 16;
    }
    if (total != off)
        return -25;
    if (m_data != 0) {
        int order = 64 - __builtin_clzl(m_size - 1);
        if (order < 12)
            order = 12;
        free_pages(t_page_pool, (u64)m_data, order);
    }
    m_data = data;
    m_size = total;
    for (int i = 0; i < 5; i++)
        m_sections[i] = sections[i];
    return 0;
}

int set_access_table(const unsigned char *data, u64 size)
{
    return g_access_table->set(data, size);
}

void access_table_init()
{
    g_access_table = new (std::nothrow) access_table;
}

int access_table::check(u64 lpar, u64 type, u64 key, u64 permissions)
{
    if (type - 1 > 3)
        return -17;
    spin_lock::lock g(&m_lock);
    if (m_data == 0)
        return lpar != 1 ? -4 : 0;
    u64 auth_id = 0;
    if (get_lpar_auth_id(lpar, &auth_id) != 0)
        return -6;
    const unsigned char *s = m_sections[type];
    if (s == 0)
        return -4;
    const access_entry *e = (const access_entry *)(s + 16);
    for (u64 n = be64(s + 8) >> 5; n != 0; n--, e++) {
        u64 k = be64(e->key);
        if ((k == 0 || k == key) &&
            (be64(e->auth_id) & be64(e->mask)) == (auth_id & be64(e->mask)))
            return (permissions & be64(e->permissions)) != permissions ? -4 : 0;
    }
    return -4;
}

int check_access(u64 lpar, u64 type, u64 key, u64 permissions)
{
    return g_access_table->check(lpar, type, key, permissions);
}

#include "unit_static.h"
