#include "hvcall.h"
#include "event_port.h"

struct repository_key {
    u64 key[4];
    u64 path[4];
};

struct repository_value {
    int flags;
    u64 v1;
    u64 v2;
};

class repository;
u64 repository_read(repository *r, repository_key *k, repository_value *v, int lock);

extern char __lv1_va_base[], __lv1_pa_base[];

void lv1_read_repository_node(hvcall_frame *f)
{
    repository_value v;
    repository_key k;

    v.v2 = 0;
    v.flags = 0;
    v.v1 = 0;
    k.key[0] = f->in[1];
    k.key[1] = f->in[2];
    k.key[2] = f->in[3];
    k.key[3] = f->in[4];
    k.path[0] = f->in[1];
    k.path[1] = f->in[2];
    k.path[2] = f->in[3];
    k.path[3] = f->in[4];
    u64 id = f->in[0];
    lpar *l = (lpar *)table_get(g_partition_table, id);
    if (id == 0 || l == 0) {
        f->out[2] = v.v2;
        f->out[1] = v.v1;
        f->out[0] = LV1_STATUS(1, LV1_NO_ENTRY);
        return;
    }
    u64 r = repository_read((repository *)((char *)l->m_data + (long)__lv1_va_base - (long)__lv1_pa_base), &k, &v, 1);
    f->out[2] = v.v2;
    f->out[0] = r;
    f->out[1] = v.v1;
}
