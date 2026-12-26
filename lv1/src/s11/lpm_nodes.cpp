#define LINEAR_TABLE_FIND
#include "lpm.h"
#include "lpar.h"
#include "addr_pair.h"
#include "loader_param.h"
#include "hvcall_record.h"

extern "C" void *memcpy(void *d, const void *s, unsigned long n);

struct repository_name {
    u64 id[4];
};
struct repository_value {
    unsigned int lock;
    u64 data[2];
};
class repository {
public:
    u64 create_node(repository_name &n, repository_value &v, bool lock);
    u64 get_node(repository_name &n, repository_value &v, bool lock);
};
void repository_name_from_path(const char *s, u64 len, u64 *out);

int sub_2BF2EC();

struct lpm_spider_ddr_view {
    char pad0[0x28];
    bool m_ok;
};
extern lpm_spider_ddr_view *g_spider_ddr;

static inline repository *system_repository()
{
    lpar *p = 0;
    if (1 <= g_partition_table->last_id() && !g_partition_table->is_available(1))
        p = (lpar *)g_partition_table->find(1);
    u64 a, b;
    ADDR_PAIR(a, b, sym_600540, sym_600540b);
    return (repository *)((u64)p->m_data + a - b);
}

void lpm_start(void *)
{
    repository *r = system_repository();
    int n = sub_2BF2EC();
    for (int i = 0; i != n; i++) {
        char lpar_key[] = "be.0.lpm.lpar";
        char priv_key[] = "be.0.lpm.priv";
        lpar_key[3] += i;
        priv_key[3] += i;
        loader_param_table *t = loader_params();
        u64 priv = 0;
        u64 owner = 0;
        if (!loader_param_get(t, lpar_key, &owner))
            owner = 3;
        if (!loader_param_get(t, priv_key, &priv))
            priv = 0x600301;
        if (g_spider_ddr == 0 || !g_spider_ddr->m_ok)
            priv &= ~0x200UL;
        repository_value v;
        v.lock = 0;
        u64 w[4] = { owner, priv, 0, 0 };
        memcpy(v.data, w, sizeof v.data);
        repository_name name;
        name.id[0] = 0;
        name.id[1] = (unsigned int)i;
        name.id[2] = 0;
        name.id[3] = 0;
        repository_name_from_path("\\", 32, name.id);
        r->create_node(name, v, false);
    }
}

long lpm_get_privileges(u32 node_id, lpm_privileges *p)
{
    repository_value v;
    u64 w[4];
    w[2] = 0;
    w[3] = 0;
    repository_name name;
    name.id[0] = 0;
    name.id[2] = 0;
    name.id[3] = 0;
    name.id[1] = node_id;
    v.lock = 0;
    w[0] = 0;
    w[1] = 0;
    memcpy(v.data, w, sizeof v.data);
    repository_name_from_path("\\", 32, name.id);
    long rc;
    if (__builtin_expect(system_repository()->get_node(name, v, false) == 0, 1)) {
        rc = 0;
        u64 bits = v.data[1];
        p->m_mask = v.data[0];
        p->m_p0 = (int)bits & 1;
        p->m_p1 = (bits & 0x100) != 0;
        p->m_p2 = (bits & 0x200) != 0;
        p->m_p3 = (bits & 0x400) != 0;
        p->m_p5 = (bits & 0x20000) != 0;
        p->m_p6 = (bits & 0x40000) != 0;
        p->m_p7 = (bits & 0x80000) != 0;
        p->m_p8 = (bits & 0x100000) != 0;
        p->m_p9 = (bits & 0x200000) != 0;
        p->m_p10 = (bits & 0x400000) != 0;
    } else
        rc = 3;
    return rc;
}

HVCALL_RECORD(g_lpm_hvcall_140, 140, lv1_construct_lpm);
HVCALL_RECORD(g_lpm_hvcall_141, 141, lv1_destruct_lpm);
HVCALL_RECORD(g_lpm_hvcall_142, 142, lv1_start_lpm);
HVCALL_RECORD(g_lpm_hvcall_143, 143, lv1_stop_lpm);
HVCALL_RECORD(g_lpm_hvcall_144, 144, lv1_copy_lpm_trace_buffer);
HVCALL_RECORD(g_lpm_hvcall_243, 243, lv1_lpm_hcall_243);
HVCALL_RECORD(g_lpm_hvcall_145, 145, lv1_add_lpm_event_bookmark);
HVCALL_RECORD(g_lpm_hvcall_146, 146, lv1_delete_lpm_event_bookmark);
HVCALL_RECORD(g_lpm_hvcall_147, 147, lv1_set_lpm_interrupt_mask);
HVCALL_RECORD(g_lpm_hvcall_148, 148, lv1_get_lpm_interrupt_status);
HVCALL_RECORD(g_lpm_hvcall_149, 149, lv1_set_lpm_general_control);
HVCALL_RECORD(g_lpm_hvcall_150, 150, lv1_set_lpm_interval);
HVCALL_RECORD(g_lpm_hvcall_151, 151, lv1_set_lpm_trigger_control);
HVCALL_RECORD(g_lpm_hvcall_152, 152, lv1_set_lpm_counter_control);
HVCALL_RECORD(g_lpm_hvcall_153, 153, lv1_set_lpm_group_control);
HVCALL_RECORD(g_lpm_hvcall_154, 154, lv1_set_lpm_debug_bus_control);
HVCALL_RECORD(g_lpm_hvcall_155, 155, lv1_set_lpm_counter);
HVCALL_RECORD(g_lpm_hvcall_156, 156, lv1_set_lpm_signal);
HVCALL_RECORD(g_lpm_hvcall_157, 157, lv1_set_lpm_spr_trigger);
