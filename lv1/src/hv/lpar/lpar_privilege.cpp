#define LINEAR_TABLE_FIND
#include "hvcall.h"
#include "lpar.h"
#include "lpar_privilege.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

struct repository_name {
    u64 id[4];

    repository_name() { }
    repository_name(u64 a, u64 b, u64 c, u64 d)
    {
        u64 t[4] = { a, b, c, d };
        memcpy(id, t, sizeof id);
    }
};
struct repository_value {
    unsigned int lock;
    u64 data[2];

    repository_value() : lock(0) { memset(data, 0, sizeof data); }
};

class repository {
public:
    u64 get_node(repository_name &n, repository_value &v, bool lock);
};

void repository_name_from_path(const char *s, u64 len, u64 *out);

static inline repository *system_repository()
{
    lpar *p = 0;
    if (1 <= g_partition_table->last_id() && !g_partition_table->is_available(1))
        p = (lpar *)g_partition_table->find(1);
    u64 a, b;
    ADDR_PAIR(a, b, sym_600540, sym_600540b);
    return (repository *)((u64)p->m_data + a - b);
}

u64 system_repository_value(repository_name &n)
{
    repository_value v;
    u64 unused[2];
    memset(unused, 0, sizeof unused);
    if (__builtin_expect(system_repository()->get_node(n, v, false) != 0, 0))
        return 0;
    return v.data[0];
}

extern repository_name *g_privileged_lpars_name;

bool lpar_is_privileged(u64 lpar)
{
    return system_repository_value(*g_privileged_lpars_name) >> lpar & 1;
}

void privileged_lpars_name_init()
{
    repository_name *n = new (std::nothrow) repository_name(0, 0, 0, 0);
    if (n != 0)
        repository_name_from_path("\\", 32, n->id);
    g_privileged_lpars_name = n;
}
