#define IOSYS_REPOSITORY_UNIT
#include "iosys_sb_epcic.h"
#include "loader_param.h"
#include "console.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

extern "C" void *memset(void *d, int c, unsigned long n);

class ostream;
extern ostream g_console_ostream __asm__("g_console");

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

    repository_value(u64 a, u64 b) : lock(0)
    {
        u64 t[2] = { a, b };
        memcpy(data, t, sizeof data);
    }
};
ostream &operator<<(ostream &c, const repository_name &n);
void repository_name_from_path(const char *s, u64 len, u64 *out);

class repository {
public:
    int create(const repository_name *n, const repository_value *v, bool lock);
    int modify(const repository_name *n, const repository_value *v, bool lock);
};
extern repository *g_lv1_repository;

const char *g_repo_key_bus = "bus";
const char *g_repo_key_dev = "dev";
const char *g_repo_key_reg = "reg";
const char *g_repo_key_id = "id";
const char *g_repo_key_intr = "intr";
const char *g_repo_key_type = "type";
const char *g_repo_key_data = "data";
const char *g_repo_key_pci_bus = "pci_bus";
const char *g_repo_key_pci_dev = "pci_dev";
const char *g_repo_key_pci_fun = "pci_fun";
const char *g_repo_key_num_dev = "num_dev";

void iosys_create_node(const repository_name &n, const repository_value &v)
{
    int rc = g_lv1_repository->create(&n, &v, false);
    if (rc == -7)
        rc = g_lv1_repository->modify(&n, &v, false);
    if (rc != 0) {
        console_puts("PANIC: Can't create node: name = ");
        g_console_ostream << n;
        console_puts("\n");
        abort();
    }
}

void bus_key(char *out, const char *name)
{
    const char *b = g_repo_key_bus;
    u64 n = strlen(b);
    memcpy_stub(out, b, n + 1);
    out[n] = '.';
    out[n + 1] = 0;
    u64 m = strlen(out);
    memcpy_stub(out + m, name, strlen(name) + 1);
}

void dev_key(char *out, const char *name)
{
    char tmp[32];
    const char *d = g_repo_key_dev;
    u64 n = strlen(d);
    memcpy_stub(tmp, d, n + 1);
    tmp[n] = '.';
    (tmp + n)[1] = 0;
    u64 m = strlen(tmp);
    memcpy_stub(tmp + m, name, strlen(name) + 1);
    bus_key(out, tmp);
}

void reg_key(char *out, const char *name)
{
    char tmp[32];
    const char *r = g_repo_key_reg;
    u64 n = strlen(r);
    memcpy_stub(tmp, r, n + 1);
    tmp[n] = '.';
    (tmp + n)[1] = 0;
    u64 m = strlen(tmp);
    memcpy_stub(tmp + m, name, strlen(name) + 1);
    dev_key(out, tmp);
}

void create_bus_nodes(u64 bus, u64 id0, u64 id1, u64 type, u64 num_dev)
{
    char key[32];
    repository_name name(0, 0, 0, 0);
    bus_key(key, g_repo_key_id);
    repository_name_from_path(key, strlen(key), name.id);
    repository_name nm((name.id[0] >> 32) + bus, name.id[1], name.id[2], name.id[3]);
    repository_value v(id0, id1);
    iosys_create_node(nm, v);
    repository_name name2(0, 0, 0, 0);
    bus_key(key, g_repo_key_type);
    repository_name_from_path(key, strlen(key), name2.id);
    repository_name nm2((name2.id[0] >> 32) + bus, name2.id[1], name2.id[2], name2.id[3]);
    repository_value v2(type, 0);
    iosys_create_node(nm2, v2);
    repository_name name3(0, 0, 0, 0);
    bus_key(key, g_repo_key_num_dev);
    repository_name_from_path(key, strlen(key), name3.id);
    repository_name nm3((name3.id[0] >> 32) + bus, name3.id[1], name3.id[2], name3.id[3]);
    repository_value v3(num_dev, 0);
    iosys_create_node(nm3, v3);
}

void create_bus_nodes_id(u64 bus, u64 id, u64 type, u64 num_dev)
{
    create_bus_nodes(bus, id, 0, type, num_dev);
}

void create_pci_nodes(u64 bus, u64 dev, u8 pci_bus_no, u8 pci_dev, u8 pci_fn)
{
    char key[32];
    repository_name name(0, 0, 0, 0);
    dev_key(key, g_repo_key_pci_bus);
    repository_name_from_path(key, strlen(key), name.id);
    repository_name nm((name.id[0] >> 32) + bus, name.id[1] + dev, name.id[2], name.id[3]);
    repository_value v(pci_bus_no, 0);
    iosys_create_node(nm, v);
    repository_name name2(0, 0, 0, 0);
    dev_key(key, g_repo_key_pci_dev);
    repository_name_from_path(key, strlen(key), name2.id);
    repository_name nm2((name2.id[0] >> 32) + bus, name2.id[1] + dev, name2.id[2], name2.id[3]);
    repository_value v2(pci_dev, 0);
    iosys_create_node(nm2, v2);
    repository_name name3(0, 0, 0, 0);
    dev_key(key, g_repo_key_pci_fun);
    repository_name_from_path(key, strlen(key), name3.id);
    repository_name nm3((name3.id[0] >> 32) + bus, name3.id[1] + dev, name3.id[2], name3.id[3]);
    repository_value v3(pci_fn, 0);
    iosys_create_node(nm3, v3);
}

void create_dev_nodes(u64 bus, u64 dev, u64 id, u64 type)
{
    char key[32];
    repository_name name(0, 0, 0, 0);
    dev_key(key, g_repo_key_id);
    repository_name_from_path(key, strlen(key), name.id);
    repository_name nm((name.id[0] >> 32) + bus, name.id[1] + dev, name.id[2], name.id[3]);
    repository_value v(id, 0);
    iosys_create_node(nm, v);
    repository_name name2(0, 0, 0, 0);
    dev_key(key, g_repo_key_type);
    repository_name_from_path(key, strlen(key), name2.id);
    repository_name nm2((name2.id[0] >> 32) + bus, name2.id[1] + dev, name2.id[2], name2.id[3]);
    repository_value v2(type, 0);
    iosys_create_node(nm2, v2);
}

int iosys_create_node_by_keys(u64 v0, u64 v1, const char *key, u64 index, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, index);
    repository_name name;
    memset(&name, 0, sizeof name);
    int i = 0;
    for (;;) {
        if (i == 0) {
            i = 1;
            u64 len = strlen(key);
            if (len > 8)
                return -17;
            memcpy_stub(&name.id[0], key, len);
            name.id[0] = (name.id[0] >> 32) + index;
        }
        const char *k = __builtin_va_arg(ap, const char *);
        if (k == 0)
            break;
        u64 x = __builtin_va_arg(ap, u64);
        u64 len = strlen(k);
        int j = i++;
        if (len > 8)
            return -17;
        memcpy_stub(&name.id[j], k, len);
        name.id[j] += x;
        if (i > 3)
            break;
    }
    repository_name n = name;
    repository_value v(v0, v1);
    iosys_create_node(n, v);
    return 0;
}

void create_reg_nodes(u64 bus, u64 dev, u64 reg, u64 type, u64 addr, u64 size)
{
    char key[32];
    repository_name name(0, 0, 0, 0);
    reg_key(key, g_repo_key_type);
    repository_name_from_path(key, strlen(key), name.id);
    repository_name nm((name.id[0] >> 32) + bus, name.id[1] + dev, name.id[2] + reg, name.id[3]);
    repository_value v(type, 0);
    iosys_create_node(nm, v);
    repository_name name2(0, 0, 0, 0);
    reg_key(key, g_repo_key_data);
    repository_name_from_path(key, strlen(key), name2.id);
    repository_name nm2((name2.id[0] >> 32) + bus, name2.id[1] + dev, name2.id[2] + reg, name2.id[3]);
    repository_value v2(addr, size);
    iosys_create_node(nm2, v2);
}

static inline void intr_key(char *out)
{
    char tmp[32];
    const char *k = g_repo_key_intr;
    u64 n = strlen(k);
    memcpy_stub(tmp, k, n + 1);
    char *p = tmp + n;
    p[0] = '.';
    p[1] = 0;
    tmp[strlen(tmp)] = 0;
    dev_key(out, tmp);
}

void create_intr_node(u64 bus, u64 dev, u64 intr, u64 type, u64 value)
{
    char key[32];
    repository_name name(0, 0, 0, 0);
    intr_key(key);
    repository_name_from_path(key, strlen(key), name.id);
    repository_name nm((name.id[0] >> 32) + bus, name.id[1] + dev, name.id[2] + intr, name.id[3]);
    repository_value v(type, value);
    iosys_create_node(nm, v);
}

void create_pci_bus_nodes(u64 bus, u64 type, u64 count, u64 dev_type, pci_bus *b)
{
    u64 n = 0;
    if (count != 0) {
        u64 dev = 0;
        for (u64 i = 0; i != count; i++) {
            pci_device *d = b->device_at(i);
            if (__builtin_expect(d == 0, 0))
                return;
            u64 id = d->m_id;
            if (!b->is_listed(d->m_vendor, d->m_device) || b->is_valid_device(id)
                || (b->is_hidden(d->m_vendor, d->m_device) && d->is_disabled())) {
                create_dev_nodes(bus, dev, id, dev_type);
                create_pci_nodes(bus, dev, d->m_bus, d->m_dev, d->m_fn);
                if (b->is_valid_device(id)) {
                    create_intr_node(bus, dev, 0, 2, 0);
                    create_intr_node(bus, dev, 1, 2, 1);
                    create_intr_node(bus, dev, 2, 2, 2);
                } else
                    create_intr_node(bus, dev, 0, 1, *(int *)d->m_148);
                u8 bars = d->assigned_bars();
                for (u64 r = 0; r != bars; r++) {
                    u64 addr, size;
                    if (d->has_mem_bar((u8)r)) {
                        d->get_mem_bar((u8)r, &addr, &size);
                        create_reg_nodes(bus, dev, r, 1, addr, size);
                    } else {
                        d->get_io_bar((u8)r, &addr, &size);
                        create_reg_nodes(bus, dev, r, 2, addr, size);
                    }
                }
                n++;
                dev++;
            }
        }
    }
    create_bus_nodes(bus, bus, 0, type, n);
}

void pcie_bus_changed()
{
    pcie_bus *b = get_pcie_bus();
    u64 n = 0;
    if (b != 0)
        n = b->m_count;
    create_pci_bus_nodes(3, 2, n, 2, b);
}

pci_bus *get_pci_bus();

void pci_bus_changed()
{
    pci_bus *b = get_pci_bus();
    u64 n = 0;
    if (b != 0)
        n = b->m_count;
    create_pci_bus_nodes(2, 1, n, 1, b);
}

void create_sb_reg_nodes(u64 dev)
{
    create_dev_nodes(1, dev, 3, 6);
    sb_bridge *p = get_ioif()->m_bridge;
    if (p != 0 && p->present()) {
        iosys_mapped_region *r = p->m_forward3;
        create_reg_nodes(1, dev, 0, 5, r->m_region->m_base + r->m_offset, r->m_size);
    }
    loader_param_table *t = loader_params();
    if (t != 0) {
        u64 v;
        if ((u8)loader_param_get(t, "sys.hw.config", &v) && (long)v >= 0)
            create_intr_node(1, dev, 0, 5, 47);
    }
}

void create_sb_nodes()
{
    if (get_ioif() == 0)
        return;
    create_dev_nodes(1, 0, 0, 3);
    create_intr_node(1, 0, 0, 2, 0);
    if (get_sb_dma_device(0) == 0)
        return;
    u64 addr, size;
    create_dev_nodes(1, 1, 1, 4);
    create_intr_node(1, 1, 0, 3, 16);
    create_intr_node(1, 1, 1, 4, 10);
    ioif_device *d = get_ioif()->device(3);
    d->region_base(1, &addr);
    d->region_size(1, &size);
    create_reg_nodes(1, 1, 0, 3, addr, size);
    d->region_base(2, &addr);
    d->region_size(2, &size);
    create_reg_nodes(1, 1, 1, 4, addr, size);
    if (get_sb_dma_device(1) == 0)
        return;
    create_dev_nodes(1, 2, 2, 4);
    create_intr_node(1, 2, 0, 3, 17);
    create_intr_node(1, 2, 1, 4, 11);
    d = get_ioif()->device(4);
    d->region_base(1, &addr);
    d->region_size(1, &size);
    create_reg_nodes(1, 2, 0, 3, addr, size);
    d->region_base(2, &addr);
    d->region_size(2, &size);
    create_reg_nodes(1, 2, 1, 4, addr, size);
    create_sb_reg_nodes(3);
    create_bus_nodes(1, 1, get_ioif()->chip_id_word(), 4, 4);
}

struct bus4_table;
extern bus4_table *g_bus4;
void create_bus4_nodes(bus4_table *t);

void create_iosys_nodes()
{
    create_bus_nodes(0, 0, 0, 3, 1);
    create_dev_nodes(0, 0, 0, 0);
    create_sb_nodes();
    pci_bus *b = get_pci_bus();
    u64 n = 0;
    if (b != 0)
        n = b->m_count;
    create_pci_bus_nodes(2, 1, n, 1, b);
    pcie_bus *e = get_pcie_bus();
    n = 0;
    if (e != 0)
        n = e->m_count;
    create_pci_bus_nodes(3, 2, n, 2, e);
    create_bus4_nodes(g_bus4);
}
