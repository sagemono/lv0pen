#define LINEAR_TABLE_FIND
#include "hvcall.h"
#include "lpar.h"
#include "table.h"
#include "addr_pair.h"
#include "rw_spin_lock.h"

class ostream {
public:
    void set_base(int base);
};

void put_string(const char *s);
void put_number(u64 v, int base, int width);
void put_u64(u64 v);

extern "C" void *memcpy(void *d, const void *s, unsigned long n);
extern "C" void *memset(void *d, int c, unsigned long n);

class base_2c8e80 : public auto_release_object {
public:
    u64 next;
    unsigned int so_key;

    base_2c8e80(u64 n, unsigned int so) : next(n), so_key(so) { }
    virtual ~base_2c8e80();
};

struct repository_name;
struct repository_value;

struct repository_name;
struct repository_value;

struct repository_name {
    u64 id[4];

    repository_name() { }
    repository_name(const repository_name &o) { memcpy(id, o.id, sizeof id); }
    repository_name(u64 a, u64 b, u64 c, u64 d)
    {
        u64 t[4] = { a, b, c, d };
        memcpy(id, t, sizeof id);
    }
};

extern unsigned int g_repository_hash_mask;

struct repository_hash_op {
    static unsigned int hash(repository_name k)
    {
        u64 ad = k.id[0] ^ k.id[3];
        u64 bc = k.id[1] ^ k.id[2];
        return (ad >> 32 ^ bc) ^ (bc >> 32 ^ ad);
    }
};

class repository_table : public table_base {
public:
    repository_table(u64 &status)
    {
        if (status == 0)
            status = this->status;
    }
    virtual ~repository_table() { }

    unsigned int hash_of(const repository_name &n)
    {
        return repository_hash_op::hash(n) & ~g_repository_hash_mask;
    }

    void count_insert();
    void count_erase();

    u64 *find(const repository_name &n);
    inline long insert_into(const repository_name &n, const repository_value &v, int create);
    long insert(const repository_name &n, const repository_value &v);
    long insert_initial(const repository_name &n, const repository_value &v);
    long erase(const repository_name &n);
};

u64 *repository_table::find(const repository_name &n)
{
    const u64 *key = n.id;
    unsigned int hash = hash_of(n);
    unsigned int so = reverse_bits(hash) | 1;
    table_pos c = seek(bucket(hash, 1), so);
    if (c.link == 0)
        return 0;
    for (;;) {
        table_node *n = (table_node *)(c.node & ~(u64)1);
        if (n == 0 || n->so_key > so)
            return 0;
        u64 next = n->next;
        if (next & 1) {
            if (compare_and_swap(c.link, (u64)n, next & ~(u64)1) == (u64)n) {
                n->release();
                c = seek(bucket(hash, 1), so);
                continue;
            }
        }
        if (n->so_key == so) {
            int i;
            for (i = 0; i < 4; i++)
                if (n->entry[i] != key[i])
                    break;
            if (i == 4)
                return n->entry;
        }
        switch (c.next()) {
        case 0:
            continue;
        case 2:
            c = seek(bucket(hash, 1), so);
            continue;
        }
        return 0;
    }
}

ostream &operator<<(ostream &c, const repository_name &n)
{
    const u64 *key = n.id;
    c.set_base(16);
    put_number((u64)key, 16, 16);
    put_string(" [");
    put_u64(key[0]);
    put_string(", ");
    put_u64(key[1]);
    put_string(", ");
    put_u64(key[2]);
    put_string(", ");
    put_u64(key[3]);
    put_string("] ");
    return c;
}

struct repository_value {
    rw_spin_lock lock;
    u64 data[2];

    repository_value() { memset(data, 0, sizeof data); }
    repository_value(u64 a, u64 b)
    {
        u64 t[2] = { a, b };
        memcpy(data, t, sizeof data);
    }
    repository_value(const repository_value &o) { memcpy(data, o.data, sizeof data); }
    repository_value &operator=(const repository_value &o)
    {
        memcpy(data, o.data, sizeof data);
        return *this;
    }
};

class repository_hash_entry : public base_2c8e80 {
public:
    repository_name name;
    repository_value value;

    repository_hash_entry(u64 next, unsigned int so, const repository_name &n, const repository_value &v)
        : base_2c8e80(next, so), name(n), value(v) { }
    virtual ~repository_hash_entry();
};

repository_hash_entry::~repository_hash_entry()
{
}

inline long repository_table::insert_into(const repository_name &n, const repository_value &v, int create)
{
    const u64 *key = n.id;
    table_pos c;
    unsigned int hash = hash_of(n);
    unsigned int so = reverse_bits(hash) | 1;
restart:
    do
        new (&c) table_pos(seek(bucket(hash, create), so));
    while (c.link == 0);
    table_node *t = (table_node *)(c.node & ~(u64)1);
    for (;;) {
        if (__builtin_expect(t == 0, 0) || __builtin_expect(so < t->so_key, 1)) {
            repository_hash_entry *e = new (std::nothrow) repository_hash_entry((u64)t, so, n, v);
            if (e == 0)
                return 1;
            if (compare_and_swap(c.link, (u64)t, (u64)e) != (u64)t)
                goto restart;
            e->add_ref();
            count_insert();
            return 0;
        }
        if (t->so_key == so) {
            int i;
            for (i = 0; i < 4; i++)
                if (t->entry[i] != key[i])
                    break;
            if (i == 4)
                return 4;
        }
        switch (c.next()) {
        case 0:
        case 1:
            t = (table_node *)(c.node & ~(u64)1);
            break;
        case 2:
            c = seek(bucket(hash, create), so);
            break;
        }
    }
}

long repository_table::insert(const repository_name &n, const repository_value &v)
{
    return insert_into(n, v, 0);
}

long repository_table::erase(const repository_name &n)
{
    const u64 *key = n.id;
    table_pos c;
    long r = 3;
    unsigned int hash = hash_of(n);
    unsigned int so = reverse_bits(hash) | 1;
    new (&c) table_pos(seek(bucket(hash, 1), so));
    if (c.link == 0)
        return 3;
    for (;;) {
        table_node *t = (table_node *)(c.node & ~(u64)1);
        if (t == 0 || t->so_key > so)
            return r;
        u64 next = t->next;
        if (next & 1) {
            if (compare_and_swap(c.link, (u64)t, next & ~(u64)1) == (u64)t) {
                t->release();
                c = seek(bucket(hash, 1), so);
                continue;
            }
        }
        if (t->so_key == so) {
            int i;
            for (i = 0; i < 4; i++)
                if (t->entry[i] != key[i])
                    break;
            if (i == 4) {
                u64 nx = t->next;
                u64 clean = nx & ~(u64)1;
                if (nx != (clean | 1)) {
                    if (compare_and_swap(&t->next, nx, clean | 1) != nx) {
                        c = seek(bucket(hash, 1), so);
                        continue;
                    }
                    r = 0;
                }
                if (compare_and_swap(c.link, (u64)t, clean) == (u64)t) {
                    t->release();
                    count_erase();
                    return r;
                }
                c = seek(bucket(hash, 1), so);
                continue;
            }
        }
        switch (c.next()) {
        case 0:
            continue;
        case 2:
            c = seek(bucket(hash, 1), so);
            continue;
        }
        return r;
    }
}

struct goi_context;

class repository {
public:
    lpar *owner;
    repository_table nodes;

    repository(lpar *p, u64 &status) : owner(p), nodes(status) { }

    u64 create_node(repository_name &n, repository_value &v, bool lock);
    u64 create_node_initial(repository_name &n, repository_value &v, bool lock);
    u64 get_node(repository_name &n, repository_value &v, bool lock);
    u64 modify_node(repository_name &n, repository_value &v, bool lock);
    inline u64 remove_node(repository_name &n, bool lock);

    static u64 create_node_impl(u64 id, repository_name &n, repository_value &v, bool lock);
    static u64 get_node_value_impl(u64 id, repository_name &n, repository_value &v, bool lock);
    static u64 modify_node_value_impl(u64 id, repository_name &n, repository_value &v, bool lock);
    static u64 remove_node_impl(u64 id, repository_name &n, bool lock);

    static void goi_create_repository_node(goi_context *c);
    static void goi_get_repository_node_value(goi_context *c);
    static void goi_modify_repository_node_value(goi_context *c);
    static void goi_remove_repository_node(goi_context *c);
};

static const unsigned char s_where_locked[4] = { 1, 2, 3, 4 };
static const unsigned char s_where[4] = { 2, 3, 4, 5 };

static inline u64 where_status(const unsigned char *where, int code)
{
    unsigned char w0 = where[0], w1 = where[1], w2 = where[2], w3 = where[3];
    u64 s = (u32)code;
    if (w0 != 0)
        s |= (u64)1 << (w0 + 31);
    if (w1 != 0)
        s |= (u64)1 << (w1 + 31);
    if (w2 != 0)
        s |= (u64)1 << (w2 + 31);
    if (w3 != 0)
        s |= (u64)1 << (w3 + 31);
    return s;
}

u64 repository::create_node(repository_name &n, repository_value &v, bool lock)
{
    const unsigned char *where;
    unsigned long e;

    where = lock ? s_where_locked : s_where;
    if (lock)
        e = nodes.insert(n, v);
    else
        e = nodes.insert(n, v);
    u64 s = 0;
    switch (e) {
    case 0:
        break;
    case 1:
        s = LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
        break;
    case 4:
        s = where_status(where, LV1_DUPLICATE_ENTRY);
        break;
    default:
        s = LV1_STATUS(0, LV1_INTERNAL_ERROR);
        break;
    }
    return s;
}

struct repository_entry {
    repository_name name;
    repository_value value;
};

u64 repository::get_node(repository_name &n, repository_value &v, bool lock)
{
    repository_entry *e = (repository_entry *)nodes.find(n);
    if (e == 0)
        return LV1_STATUS(0x1e, LV1_NO_ENTRY);
    repository_name name(e->name);
    repository_value value(e->value);
    repository_value &val = e->value;
    rw_spin_lock::reader_lock g(&val.lock);
    v = val;
    return 0;
}

long repository_table::insert_initial(const repository_name &n, const repository_value &v)
{
    return insert_into(n, v, 1);
}

u64 repository::create_node_initial(repository_name &n, repository_value &v, bool lock)
{
    const unsigned char *where;
    unsigned long e;

    where = lock ? s_where_locked : s_where;
    if (lock)
        e = nodes.insert_initial(n, v);
    else
        e = nodes.insert_initial(n, v);
    u64 s = 0;
    switch (e) {
    case 0:
        break;
    case 1:
        s = LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
        break;
    case 4:
        s = where_status(where, LV1_DUPLICATE_ENTRY);
        break;
    default:
        s = LV1_STATUS(0, LV1_INTERNAL_ERROR);
        break;
    }
    return s;
}

u64 repository::modify_node(repository_name &n, repository_value &v, bool lock)
{
    const unsigned char *where;
    repository_entry *e;

    where = lock ? s_where_locked : s_where;
    if (lock)
        e = (repository_entry *)nodes.find(n);
    else
        e = (repository_entry *)nodes.find(n);
    if (e == 0)
        return where_status(where, LV1_NO_ENTRY);
    repository_name name(e->name);
    repository_value value(e->value);
    repository_value &val = e->value;
    rw_spin_lock::writer_lock g(&val.lock);
    val = v;
    return 0;
}

inline u64 repository::remove_node(repository_name &n, bool lock)
{
    const unsigned char *where = lock ? s_where_locked : s_where;
    long e = nodes.erase(n);
    u64 s = 0;
    switch (e) {
    case 0:
        break;
    case 3:
        s = where_status(where, LV1_NO_ENTRY);
        break;
    default:
        s = LV1_STATUS(0, LV1_INTERNAL_ERROR);
        break;
    }
    return s;
}

class repository_coobjects {
public:
    static repository *associated_coobject(lpar *p)
    {
        u64 a, b;
        ADDR_PAIR(a, b, sym_600540, sym_600540b);
        return (repository *)((u64)p->m_data + a - b);
    }
    static void construct(u64 &status, lpar *p);
    static void destruct(lpar *p);
};

void repository_coobjects::construct(u64 &status, lpar *p)
{
    new (associated_coobject(p)) repository(p, status);
}

void repository_coobjects::destruct(lpar *p)
{
    associated_coobject(p)->nodes.~repository_table();
}

static inline lpar *partition_at(u64 id)
{
    lpar *p = 0;
    if (id <= g_partition_table->last_id() && !g_partition_table->is_available(id))
        p = (lpar *)g_partition_table->at(id);
    return p;
}

static inline lpar *find_partition(u64 id)
{
    lpar *p = 0;
    if (id <= g_partition_table->last_id() && !g_partition_table->is_available(id))
        p = (lpar *)g_partition_table->find(id);
    return p;
}

static inline lpar *find_partition_offset_first(u64 id)
{
    if (id <= g_partition_table->bucket_offset(g_partition_table->count - 1)
                  + g_partition_table->bucket_extent(g_partition_table->count - 1) - 1
        && !g_partition_table->is_available(id))
        return (lpar *)g_partition_table->find(id);
    return 0;
}

static inline lpar *partition_at_offset_first(u64 id)
{
    if (id <= g_partition_table->bucket_offset(g_partition_table->count - 1)
                  + g_partition_table->bucket_extent(g_partition_table->count - 1) - 1
        && !g_partition_table->is_available(id))
        return (lpar *)g_partition_table->at(id);
    return 0;
}

void repository::goi_get_repository_node_value(goi_context *c)
{
    hvcall_frame *f = (hvcall_frame *)c;
    repository_name n(f->in[1], f->in[2], f->in[3], f->in[4]);
    repository_value v;
    u64 id = f->in[0];
    u64 r;
    lpar *p = partition_at(id);
    if (id != 0 && p != 0)
        r = repository_coobjects::associated_coobject(p)->get_node(n, v, 1);
    else
        r = LV1_STATUS(1, LV1_NO_ENTRY);
    f->out[0] = r;
    f->out[1] = v.data[0];
    f->out[2] = v.data[1];
}

u64 repository::create_node_impl(u64 id, repository_name &n, repository_value &v, bool lock)
{
    lpar *p = find_partition_offset_first(id);
    if (id != 0 && p != 0)
        return repository_coobjects::associated_coobject(p)->create_node(n, v, lock);
    return LV1_STATUS(1, LV1_NO_ENTRY);
}

u64 repository::get_node_value_impl(u64 id, repository_name &n, repository_value &v, bool lock)
{
    lpar *p = find_partition(id);
    if (id != 0 && p != 0)
        return repository_coobjects::associated_coobject(p)->get_node(n, v, lock);
    return LV1_STATUS(1, LV1_NO_ENTRY);
}

u64 repository::modify_node_value_impl(u64 id, repository_name &n, repository_value &v, bool lock)
{
    lpar *p = find_partition(id);
    if (id != 0 && p != 0)
        return repository_coobjects::associated_coobject(p)->modify_node(n, v, lock);
    return LV1_STATUS(1, LV1_NO_ENTRY);
}

u64 repository::remove_node_impl(u64 id, repository_name &n, bool lock)
{
    lpar *p = find_partition(id);
    if (id != 0 && p != 0)
        return repository_coobjects::associated_coobject(p)->remove_node(n, lock);
    return LV1_STATUS(1, LV1_NO_ENTRY);
}

void repository::goi_create_repository_node(goi_context *c)
{
    hvcall_frame *f = (hvcall_frame *)c;
    u64 id = t_partition->m_entry.m_id;
    repository_name n(f->in[0], f->in[1], f->in[2], f->in[3]);
    repository_value v(f->in[4], f->in[5]);
    u64 r;
    lpar *p = partition_at(id);
    if (id != 0 && p != 0)
        r = repository_coobjects::associated_coobject(p)->create_node(n, v, 1);
    else
        r = LV1_STATUS(1, LV1_NO_ENTRY);
    f->out[0] = r;
}

void repository::goi_modify_repository_node_value(goi_context *c)
{
    hvcall_frame *f = (hvcall_frame *)c;
    u64 id = t_partition->m_entry.m_id;
    repository_name n(f->in[0], f->in[1], f->in[2], f->in[3]);
    repository_value v(f->in[4], f->in[5]);
    u64 r;
    lpar *p = partition_at(id);
    if (id != 0 && p != 0)
        r = repository_coobjects::associated_coobject(p)->modify_node(n, v, 1);
    else
        r = LV1_STATUS(1, LV1_NO_ENTRY);
    f->out[0] = r;
}

void repository::goi_remove_repository_node(goi_context *c)
{
    hvcall_frame *f = (hvcall_frame *)c;
    u64 id = t_partition->m_entry.m_id;
    repository_name n(f->in[0], f->in[1], f->in[2], f->in[3]);
    u64 r;
    lpar *p = partition_at_offset_first(id);
    if (id != 0 && p != 0) {
        r = 0;
        switch (repository_coobjects::associated_coobject(p)->nodes.erase(n)) {
        case 0:
            break;
        case 3:
            r = LV1_STATUS(0xf, LV1_NO_ENTRY);
            break;
        default:
            r = LV1_STATUS(0, LV1_INTERNAL_ERROR);
            break;
        }
    } else
        r = LV1_STATUS(1, LV1_NO_ENTRY);
    f->out[0] = r;
}

void repository_name_from_path_tail(const char *s, u64 len, u64 *out)
{
    if (s == 0 || len == 0 || out == 0)
        return;
    u64 i = 0;
    u64 *o = out + 1;
    for (int w = 0; w < 2; w++) {
        if (i < len) {
            const char *p = s + i;
            bool esc = false;
            u64 n = 0;
            for (u64 k = len - i; k != 0; k--) {
                unsigned char c = *p++;
                i++;
                u64 b = (u64)c << ((7 - n) * 8);
                if (!esc) {
                    esc = true;
                    if (c == '\\')
                        goto full;
                    if (c == 0) {
                        i = len;
                        goto next;
                    }
                    if (c == '.')
                        goto part;
                }
                o[w] += b;
                esc = false;
                n++;
            full:
                if (n > 7)
                    goto part;
            }
            goto next;
        part:
            if (i < len && s[i] == '.')
                i += n == 8;
        }
    next:;
    }
}

void repository_name_from_path(const char *s, u64 len, u64 *out)
{
    if (s == 0 || len == 0 || out == 0)
        return;
    u64 i = 0;
    for (int w = 0; w < 4; w++) {
        if (i < len) {
            const char *p = s + i;
            bool esc = false;
            u64 n = 0;
            for (u64 k = len - i; k != 0; k--) {
                unsigned char c = *p++;
                i++;
                u64 b = (u64)c << ((7 - n) * 8);
                if (!esc) {
                    esc = true;
                    if (c == '\\')
                        goto full;
                    if (c == 0) {
                        i = len;
                        goto next;
                    }
                    if (c == '.')
                        goto part;
                }
                out[w] += b;
                esc = false;
                n++;
            full:
                if (n > 7)
                    goto part;
            }
            goto next;
        part:
            if (i < len && s[i] == '.')
                i += n == 8;
        }
    next:;
    }
}

static hvcall_entry s_hvcalls[] = {
    { 90, (void (*)(hvcall_frame *))repository::goi_create_repository_node },
    { 91, (void (*)(hvcall_frame *))repository::goi_get_repository_node_value },
    { 92, (void (*)(hvcall_frame *))repository::goi_modify_repository_node_value },
    { 93, (void (*)(hvcall_frame *))repository::goi_remove_repository_node },
};

void register_repository_hvcalls()
{
    register_hvcalls(4, s_hvcalls);
}

extern u64 g_iosys_unit_count;
struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};
static iosys_unit s_iosys_unit;
