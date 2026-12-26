#include "hvcall.h"
#include "addr_pair.h"
#include "loader_param.h"
#include "console.h"
#include "unit_counter.h"
#include "rw_spin_lock.h"

extern const u64 g_lv1_version_major;
extern const u64 g_lv1_version_minor;
u64 g_lv1_version = g_lv1_version_major << 32 | g_lv1_version_minor;
static iosys_unit s_iosys_unit;

extern "C" void *memcpy(void *d, const void *s, unsigned long n);

class ostream;
extern ostream g_console_ostream __asm__("g_console");

struct repository_name {
    u64 id[4];

    repository_name(const repository_name &o) { memcpy(id, o.id, sizeof id); }
    repository_name(u64 a, u64 b, u64 c, u64 d)
    {
        u64 t[4] = { a, b, c, d };
        memcpy(id, t, sizeof id);
    }
};

struct repository_value {
    rw_spin_lock lock;
    u64 data[2];

    repository_value(u64 a, u64 b)
    {
        u64 t[2] = { a, b };
        memcpy(data, t, sizeof data);
    }
    repository_value(const repository_value &o) { memcpy(data, o.data, sizeof data); }
};

ostream &operator<<(ostream &c, const repository_name &n);

class repository {
public:
    u64 create_node(repository_name &n, repository_value &v, bool lock);
};

void repository_name_from_path_tail(const char *s, u64 len, u64 *out);
void repository_name_from_path(const char *s, u64 len, u64 *out);

struct lv1_partition {
    char pad0[0x38];
    char *repo;
};
extern lv1_partition *g_lv1_partition;
extern repository *g_lv1_repository;

struct spu_info {
    char pad0[0x21];
    unsigned char isolated;
    char pad22[0x24 - 0x22];
    unsigned int state;
};
spu_info *get_spu_info(unsigned int i);
unsigned int spu_count();
unsigned int spu_reserved_count();

int get_config_word(u64 index, u64 *value);
extern u64 g_debug_device_kind;

struct repository_node_spec {
    const char *path;
    u64 name[4];
    const char *value_path;
    u64 value[2];
    const char *param;
    void (*create)(repository_node_spec *s);
};

extern repository_node_spec g_lv1_node_specs[32];
extern repository_node_spec g_lv1_be_node_specs[14];

void create_lv1_node(repository_name &n, repository_value &v)
{
    repository_name name = n;
    repository_value value = v;
    if (g_lv1_repository->create_node(n, v, false) != 0) {
        console_puts("PANIC: Can't create node: name = ");
        g_console_ostream << n;
        console_puts("\n");
        abort();
    }
}

void create_spu_state_node(repository_node_spec *s)
{
    u64 bits = 0;
    int shift = 56;
    for (u64 i = 0; i < spu_count(); i++) {
        spu_info *spu = get_spu_info(i);
        long in_state_1 = spu->state == 1;
        u64 b = (!spu->isolated ? 0x40UL : 0x20UL) | (in_state_1 | 0x80);
        bits |= b << shift;
        shift -= 8;
    }
    repository_name name(s->name[0], s->name[1], s->name[2], s->name[3]);
    repository_value value(bits, 0);
    repository_name_from_path(s->path, 32, name.id);
    create_lv1_node(name, value);
}

static inline void create_nodes(repository_node_spec *specs, int n)
{
    for (int i = 0; i < n; i++)
        if (specs[i].create != 0)
            specs[i].create(&specs[i]);
}

void create_lv1_repository_nodes()
{
    u64 a, b;
    ADDR_PAIR(a, b, sym_600540, sym_600540b);
    g_lv1_repository = (repository *)((u64)g_lv1_partition->repo + a - b);
    create_nodes(g_lv1_node_specs, 32);
    u64 dump_mmio = 0, plat_id;
    loader_param_get(loader_params(), "sys.lv1.dump_mmio", &dump_mmio);
    loader_param_get(loader_params(), "plat.id", &plat_id);
    create_nodes(g_lv1_be_node_specs, 14);
}

void create_debug_device_node(repository_node_spec *s)
{
    u64 v = 0;
    if (get_config_word(0, &v) != 0 || v == 0)
        return;
    u64 kind;
    switch (g_debug_device_kind) {
    case 4:
        kind = 0;
        break;
    case 11:
        kind = 1;
        break;
    case 19:
        kind = 2;
        break;
    default:
        return;
    }
    repository_name name(s->name[0], s->name[1], s->name[2], s->name[3]);
    repository_value value(kind, 0);
    repository_name_from_path(s->path, 32, name.id);
    create_lv1_node(name, value);
}

void create_mu1_size_node(repository_node_spec *s)
{
    char param[] = "mu.1.size";
    u64 size;
    if (__builtin_expect(!(unsigned char)loader_param_get(loader_params(), param, &size), 0)) {
        console_puts("PANIC: Can't get loader parameter = ");
        console_puts(param);
        console_puts("\n");
        abort();
    }
    repository_name name(s->name[0], s->name[1], s->name[2], s->name[3]);
    repository_value value(size, 0);
    repository_name_from_path(s->path, 32, name.id);
    create_lv1_node(name, value);
}

void create_param_node(repository_node_spec *s)
{
    u64 v0 = s->value[0];
    u64 v1 = s->value[1];
    if (s->param != 0) {
        u64 v;
        if (__builtin_expect(!(unsigned char)loader_param_get(loader_params(), s->param, &v), 0)) {
            console_puts("PANIC: Can't get loader parameter = ");
            console_puts(s->param);
            console_puts("\n");
            abort();
        }
        v0 = v;
    }
    repository_name name(s->name[0], s->name[1], s->name[2], s->name[3]);
    repository_value value(v0, v1);
    if (s->path != 0)
        repository_name_from_path(s->path, 32, name.id);
    if (s->value_path != 0)
        repository_name_from_path_tail(s->value_path, 16, (u64 *)&value);
    create_lv1_node(name, value);
}

void create_optional_param_node(repository_node_spec *s)
{
    if (s->param != 0) {
        u64 v;
        if (!(unsigned char)loader_param_get(loader_params(), s->param, &v))
            s->param = 0;
    }
    create_param_node(s);
}

void create_param_node_if_set(repository_node_spec *s)
{
    u64 v = 0;
    if (!(unsigned char)loader_param_get(loader_params(), s->param, &v))
        return;
    repository_name name(s->name[0], s->name[1], s->name[2], s->name[3]);
    repository_value value(v, 0);
    repository_name_from_path(s->path, 32, name.id);
    create_lv1_node(name, value);
}

void create_reserved_spu_count_node(repository_node_spec *s)
{
    repository_name name(s->name[0], s->name[1], s->name[2], s->name[3]);
    repository_value value(spu_reserved_count(), 0);
    repository_name_from_path(s->path, 32, name.id);
    create_lv1_node(name, value);
}

void create_spu_count_node(repository_node_spec *s)
{
    repository_name name(s->name[0], s->name[1], s->name[2], s->name[3]);
    unsigned int n = spu_count() - spu_reserved_count();
    repository_value value(n, 0);
    repository_name_from_path(s->path, 32, name.id);
    create_lv1_node(name, value);
}
