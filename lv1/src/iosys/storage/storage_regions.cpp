#define STORAGE_LIST_NEXT_OBJECT
#include "iosys_storage.h"
#include "console.h"
#include "loader_param.h"

int iosys_create_node_by_keys(u64 v0, u64 v1, const char *key, u64 index, ...);
u64 get_lpar_auth_id(u64 lpar, u64 *auth_id);
void repository_name_from_path(const char *s, u64 len, u64 *out);
struct storage_repository_value {
    unsigned int lock;
    u64 data[2];
};
u64 lpar_repository_get(u64 lpar, u64 *name, storage_repository_value *v, int lock);

struct storage_table_u64 {
    u64 v;
} __attribute__((packed));
struct storage_table_acl {
    storage_table_u64 laid;
    storage_table_u64 rights;
} __attribute__((packed));
struct storage_table_region {
    storage_table_u64 start;
    storage_table_u64 size;
    storage_table_acl acl[8];
} __attribute__((packed));
struct storage_table {
    char pad0[16];
    storage_table_u64 magic;
    storage_table_u64 kind;
    storage_table_u64 count;
    storage_table_u64 next;
    storage_table_region regions[8];
} __attribute__((packed));
struct storage_table_out {
    char pad0[16];
    u64 magic;
    u64 kind;
    storage_table_u64 count;
    storage_table_u64 next;
    storage_table_region regions[8];
};

static inline storage_region_slot *take_slot(storage_list<storage_region_slot> *free)
{
    storage_list_node<storage_region_slot> *n = free->pop_front();
    return n != 0 ? n->m_object : 0;
}

static inline void release_slot(storage_list<storage_region_slot> *free, storage_region_slot *r)
{
    r->m_start = 0;
    r->m_valid = false;
    r->m_size = 0;
    r->m_device = 0;
    if (free->m_head != 0)
        free->m_head->m_prev = r;
    r->m_next = free->m_head;
    r->m_prev = 0;
    free->m_head = r;
    free->m_count++;
    r->m_owner = free;
    if (free->m_tail == 0)
        free->m_tail = r;
}

static inline void push_front(storage_list<storage_region_slot> *l, storage_region_slot *r)
{
    storage_list_node<storage_region_slot> *h = l->m_head;
    if (h != 0) {
        h->m_prev = r;
        h = l->m_head;
    }
    r->m_next = h;
    r->m_prev = 0;
    l->m_head = r;
    l->m_count++;
    r->m_owner = l;
    if (l->m_tail == 0)
        l->m_tail = r;
}

void storage_regions::insert_sorted(storage_list<storage_region_slot> *l, storage_region_slot *r)
{
    storage_list_node<storage_region_slot> *n = l->m_head;
    if (n == 0) {
        r->m_prev = 0;
        r->m_next = 0;
        l->m_head = r;
        l->m_count++;
        r->m_owner = l;
        if (l->m_tail == 0)
            l->m_tail = r;
        return;
    }
    for (;;) {
        u64 k = r->key();
        if (k < n->key())
            break;
        if (n->m_next == 0) {
            storage_list<storage_region_slot> *o = n->m_owner;
            if (o != 0) {
                o->push_back(r);
            } else {
                n->m_next = r;
                r->m_prev = n;
                r->m_next = 0;
            }
            r->m_owner = l;
            return;
        }
        n = n->m_next;
    }
    storage_list_node<storage_region_slot> *p = n->m_prev;
    if (p == 0) {
        storage_list<storage_region_slot> *o = n->m_owner;
        if (o != 0) {
            push_front(o, r);
        } else {
            r->m_prev = 0;
            r->m_next = n;
            n->m_prev = r;
        }
    } else {
        r->m_prev = p;
        n->m_prev = r;
        storage_list<storage_region_slot> *o = n->m_owner;
        r->m_next = n;
        r->m_prev->m_next = r;
        if (o == 0)
            return;
        o->m_count++;
    }
    r->m_owner = l;
}

long storage_regions::write_table(u64 lpar, u64 version, u64 *tag, bool sync)
{
    m_version = version;
    memset_stub(m_buffer, 0, 4096);
    storage_table_out *t = (storage_table_out *)m_buffer;
    t->count.v = 3;
    t->next.v = version;
    t->kind = 0xDEADFACE;
    t->magic = 0x0FACE0FF;
    u64 i = 0;
    storage_region_slot *first = m_list.first();
    for (storage_region_slot *r = storage_list<storage_region_slot>::next(first); r != 0;
         r = storage_list<storage_region_slot>::next(r), i++) {
        if (r->m_persist) {
            storage_table_region *e = &t->regions[i];
            e->start.v = r->m_start;
            e->size.v = r->m_size;
            for (int j = 0; j < 8; j++) {
                e->acl[j].laid.v = r->m_acl[j].laid;
                e->acl[j].rights.v = r->m_acl[j].rights;
            }
        }
    }
    for (; i <= 7; i++)
        memset_stub(&t->regions[i], 0, sizeof t->regions[i]);
    u64 blk = m_device->m_blk_size;
    return m_device->v41(lpar, 0, m_table_start, ((blk + 4095) & -blk) / blk,
                         m_io_flags | (2UL << 32) | ((u64)(sync ? 1 : 0) << 34), (u64)m_buffer, tag);
}

long storage_regions::read_table(u64 buffer)
{
    m_device->get_type();
    if (m_device->get_type() == 14)
        m_io_flags = 4;
    int s = m_state;
    if (s == 0 || s == 3) {
        storage_region_slot *s0 = &m_slots[0];
        new (s0) storage_region_slot(m_device, 0, m_device->m_n_blocks, false, true);
        s0->m_acl[0].laid = 0x1070000001000001UL;
        s0->m_acl[0].valid = true;
        s0->m_acl[0].rights = 3;
        push_front(&m_list, s0);
        m_buffer = (u64 *)buffer;
        m_count = 1;
        if (buffer != 0) {
            m_read_block = 0;
            m_state = 1;
            long rc = m_device->read(0, 0, 0, 4096 / m_device->m_blk_size, 0, buffer, (u64 *)this);
            if (rc != 0)
                abend("failed to issue read\n");
            return rc;
        }
        m_state = 3;
        m_device->on_complete(0, 0);
        return 0;
    }
    if (__builtin_expect(s == 1, 0))
        return m_device->read(0, 0, m_read_block, 4096 / m_device->m_blk_size, 0, (u64)m_buffer,
                              (u64 *)this);
    switch (s) {
    case 2:
        break;
    default:
        return -32768;
    }
    return m_device->read(0, 0, m_read_block, 4096 / m_device->m_blk_size, 4, (u64)m_buffer,
                          (u64 *)this);
}

inline bool storage_region_slot::is_plain()
{
    u64 r = m_acl[0].rights;
    bool flash = false;
    if (r != ~0UL)
        flash = (r & 8) != 0;
    return !flash;
}

int storage_regions::update()
{
    u64 k = 0;
    storage_region_slot *r = m_list.first();
    if (__builtin_expect(r != 0, 1)) {
        do {
            if (r->m_valid && r->is_plain()) {
                iosys_create_node_by_keys(k, 0, "bus", 4, "dev", m_device->m_repository_index, "region", k,
                                          "id", 0, 0);
                iosys_create_node_by_keys(r->m_size, 0, "bus", 4, "dev", m_device->m_repository_index,
                                          "region", k, "size", 0, 0);
                iosys_create_node_by_keys(r->m_start, 0, "bus", 4, "dev", m_device->m_repository_index,
                                          "region", k, "start", 0, 0);
                iosys_create_node_by_keys(r->m_crypto != 0, 0, "bus", 4, "dev", m_device->m_repository_index,
                                          "region", k, "crypto", 0, 0);
                k++;
            }
            r = storage_list<storage_region_slot>::next(r);
        } while (__builtin_expect(r != 0, 1));
    }
    return iosys_create_node_by_keys(k, 0, "bus", 4, "dev", m_device->m_repository_index, "n_regs", 0, 0);
}

bool storage_regions::has_flash_region()
{
    storage_manager *m = m_device->m_manager;
    bool on = m->m_flash_ext_a == 1;
    if (!on)
        on = m->m_flash_ext_b == 1;
    if (!on)
        return false;
    for (storage_region_slot *r = m_list.first(); __builtin_expect(r != 0, 1); r = storage_list<storage_region_slot>::next(r))
        if (!r->is_plain())
            return true;
    return false;
}

static inline storage_region_slot *nth_region(storage_regions *rs, u64 region)
{
    storage_list_node<storage_region_slot> *n = rs->m_list.m_head;
    if (region != 0) {
        for (u64 i = 0; i < region; i++) {
            n = n->m_next;
            if (n == 0)
                return 0;
        }
    }
    return n->m_object;
}

long storage_regions::set_acl(u64 lpar, u64 region, u64 laid, u64 rights, u64 *tag)
{
    if (region - 1 > 6)
        return -17;
    storage_region_slot *r = nth_region(this, region);
    if (r == 0)
        return -6;
    if (rights == 0) {
        long rc = r->remove_acl(laid);
        if (rc != 0)
            return rc;
        return write_table(lpar, 2, tag, false);
    }
    u64 rc = r->add_acl(laid, rights);
    if (rc != 0)
        return rc;
    storage_manager *m = m_device->m_manager;
    if ((__builtin_expect(m->m_flash_ext_a == 1, 1) || m->m_flash_ext_b == 1) && (rights & 8)) {
        m_flash_pending = true;
        __asm__ volatile("lwsync" ::: "memory");
    }
    rc = write_table(lpar, 2, tag, false);
    if (rc != 0) {
        m_flash_pending = false;
        __asm__ volatile("lwsync" ::: "memory");
        return rc;
    }
    return 0;
}

long storage_regions::get_acl(u64, u64 region, u64 index, u64 *laid, u64 *rights)
{
    if (region > 7)
        return -17;
    storage_region_slot *r = nth_region(this, region);
    if (r == 0)
        return -6;
    return r->get_acl(index, laid, rights);
}

long storage_regions::check(u64 lpar, u64 region, u64 flags, u64 want)
{
    if (m_skip_acl || lpar <= 1)
        return 0;
    u64 auth;
    if (get_lpar_auth_id(lpar, &auth) != 0)
        return -4;
    if ((auth & 0x0080000000000000UL) && (flags & 2))
        return -17;
    u64 name[8] = { 0 };
    repository_name_from_path("ios.ata.region0.access", 22, name);
    storage_repository_value v = { 0, { 0, 0 } };
    if (lpar_repository_get(1, name, &v, 0) == 0)
        return 0;
    if (m_version == 0)
        return -4;
    storage_list_node<storage_region_slot> *n = m_list.m_head;
    storage_region_slot *r;
    u64 i = 0;
    bool (storage_region_slot::*plain)() = &storage_region_slot::is_plain;
    for (;;) {
        r = n->m_object;
        if ((r->*plain)()) {
            if (i == region)
                break;
            i++;
        }
        n = n->m_next;
        if (n == 0)
            return -6;
    }
    if (r == 0)
        return -6;
    bool bd_region = m_device->get_type() == 0 && m_device->get_port() == 2 && region == 1;
    u64 rights;
    if (r->find_acl(auth, &rights) == 0) {
        if ((want & rights) == 0)
            return -4;
        if ((auth & 0x0080000000000000UL) == 0 || (want & 4) == 0)
            return 0;
        return -17;
    }
    if (!bd_region || auth != 0x1020000003000001UL)
        return -4;
    return 0;
}

int storage_regions::parse_table()
{
    m_device->get_type();
    int st = m_state;
    if (st > 2)
        return 0;
    storage_table *t = (storage_table *)m_buffer;
    if (t->magic.v != 0x0FACE0FF)
        goto bad;
    {
        u64 kind = t->kind.v;
        if (kind != 0xDEADFACE) {
            if (kind == 0xDEADBEEF) {
                if (t->next.v < m_read_block + 8) {
                    m_state = 3;
                    return 0;
                }
            } else if (kind != 0xC01DBEEF) {
                goto bad;
            }
        }
    }
    m_table_format = t->count.v;
    if (t->count.v > 2) {
        m_version = t->next.v;
        if (t->next.v - 1 > 1) {
            m_state = 5;
            return 0;
        }
        storage_device *pair = m_device->v50();
        if (pair != 0 && pair->get_type() == 0 && m_state != 2) {
            m_state = 2;
            m_device->m_plain_table = true;
        }
        for (u64 i = 0; i < 8; i++) {
            storage_table_region *e = &t->regions[i];
            if (e->size.v == 0 || (m_table_start != 0 && e->start.v == 1))
                continue;
            storage_region_slot *r = take_slot(&m_free);
            if (r == 0) {
                m_state = 3;
                return -2;
            }
            new (r) storage_region_slot(m_device, t->regions[i].start.v, t->regions[i].size.v,
                                        m_state == 2, true);
            for (int j = 0; j < 8; j++) {
                r->m_acl[j].laid = e->acl[j].laid.v;
                r->m_acl[j].valid = true;
                r->m_acl[j].rights = e->acl[j].rights.v;
            }
            if (!r->is_plain()) {
                storage_device *d = m_device;
                storage_manager *m = d->m_manager;
                if (m->m_flash_ext_a == 1 || m->m_flash_ext_b == 1) {
                    storage_vflash *vf = (storage_vflash *)d->m_redirect;
                    u64 n = m_count;
                    storage_regions *tr = vf->m_target->m_regions;
                    vf->m_region = n;
                    storage_region_slot *tr_r;
                    if (n != 0) {
                        tr_r = 0;
                        if (tr->m_version != 0) {
                            storage_list_node<storage_region_slot> *p = tr->m_list.m_head;
                            for (u64 k = n; (p = p->m_next) != 0; )
                                if (--k == 0) {
                                    tr_r = p->m_object;
                                    break;
                                }
                        }
                    } else {
                        tr_r = tr->m_list.m_head->m_object;
                    }
                    vf->set_n_blocks(tr_r->m_size);
                }
            }
            insert_sorted(&m_list, r);
            m_count++;
        }
        m_state = 3;
        return 0;
    }
    m_version = 3;
    if (m_count > 7) {
        m_state = 3;
        return 0;
    }
    {
        u64 size;
        u64 kind = t->kind.v;
        if (kind == 0xDEADBEEF)
            size = t->next.v - m_read_block - 8;
        else if (kind == 0xDEADFACE)
            size = m_device->m_n_blocks - m_read_block - 8;
        else
            size = 0;
        storage_region_slot *r = take_slot(&m_free);
        if (r == 0)
            abend("");
        new (r) storage_region_slot(m_device, m_read_block + 8, size, st == 2, false);
        r->m_acl[0].valid = true;
        r->m_acl[0].laid = 0x1070000001000001UL;
        r->m_acl[0].rights = 3;
        insert_sorted(&m_list, r);
        if (++m_count == 2)
            m_table_start = t->next.v;
        u64 next;
        if (t->kind.v == 0xDEADFACE || (next = t->next.v) <= 7) {
            m_state = 3;
            return 0;
        }
        if (m_device->m_n_blocks <= next) {
            m_state = 5;
            return 0;
        }
        m_state = 1;
        m_read_block = next;
        return -9;
    }
bad:
    if (st != 2) {
        m_state = 2;
        return -9;
    }
    m_state = 3;
    m_version = 0;
    return 0;
}

storage_regions::storage_regions(storage_device *d)
    : m_device(d), m_table_start(0)
{
    m_version = 0;
    m_free.init();
    m_list.init();
    m_io_flags = 0;
    m_table_format = 0;
    m_count = 0;
    m_state = 0;
    m_buffer = 0;
    m_skip_acl = false;
    m_flash_pending = false;
    for (int i = 1; i < 8; i++)
        m_free.push_back(&m_slots[i]);
    u64 v;
    if ((u8)loader_param_get(loader_params(), "sys.ac.misc", &v) && ((u32)v & 1)) {
        console_puts("storage: ACL check will be skipped for device id ");
        g_console.set_base(16);
        put_long(m_device->m_id);
        console_puts("\n");
        m_skip_acl = true;
    }
}

long storage_regions::create(u64 lpar, u64 start, u64 count, u64 unknown, u64 laid,
                            u64 *region, u64 *tag)
{
    storage_device *d = m_device;
    if (4096 / d->m_blk_size > start)
        return -17;
    if (m_list.first()->m_size <= start)
        return -17;
    if (m_list.first()->m_size - start < count || unknown != 0)
        return -17;
    storage_region_slot *r = take_slot(&m_free);
    if (r == 0)
        return -2;
    new (r) storage_region_slot(d, start, count, (m_io_flags & 4) != 0, true);
    for (storage_region_slot *o = storage_list<storage_region_slot>::next(m_list.first()); o != 0;
         o = storage_list<storage_region_slot>::next(o)) {
        if (r->overlaps(o)) {
            r->key();
            o->key();
            release_slot(&m_free, r);
            return -7;
        }
    }
    if (r->add_acl(laid, 3) != 0) {
        release_slot(&m_free, r);
        return -32768;
    }
    insert_sorted(&m_list, r);
    m_state = 4;
    memset_stub(m_buffer, 0, 96);
    int rc = write_table(lpar, 2, tag, false);
    if (rc != 0) {
        if (r->m_owner == &m_list)
            m_list.remove(r);
        release_slot(&m_free, r);
        return rc;
    }
    u64 i = 0;
    for (storage_list_node<storage_region_slot> *n = m_list.m_head; n != 0; n = n->m_next, i++)
        if (n->m_object == r) {
            *region = i;
            return rc;
        }
    *region = ~0UL;
    return rc;
}

long storage_regions::remove(u64 lpar, u64 region, u64 *tag)
{
    if (region > 7)
        return -17;
    int rc;
    storage_list<storage_region_slot> removed;
    removed.m_count = 0;
    removed.m_head = 0;
    removed.m_tail = 0;
    if (region == 0) {
        storage_region_slot *r = storage_list<storage_region_slot>::next(m_list.first());
        if (m_table_start != 0)
            r = storage_list<storage_region_slot>::next(r);
        while (r != 0) {
            storage_region_slot *n = storage_list<storage_region_slot>::next(r);
            r->unlink();
            push_front(&removed, r);
            r = n;
        }
    } else {
        storage_region_slot *r = nth_region(this, region);
        if (r == 0)
            return -6;
        if (m_device->m_manager->m_flash_ext_a == 1 && !r->is_plain())
            return -16;
        r->unlink();
        push_front(&removed, r);
    }
    rc = write_table(lpar, 2, tag, false);
    for (storage_region_slot *r = removed.first(); r != 0; ) {
        storage_region_slot *n = storage_list<storage_region_slot>::next(r);
        r->unlink();
        if (rc == 0)
            release_slot(&m_free, r);
        else
            insert_sorted(&m_list, r);
        r = n;
    }
    if (region == 0 && rc == 0)
        m_count = 1;
    return rc;
}

storage_regions::~storage_regions()
{
    m_free.destroy();
    m_list.destroy();
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
