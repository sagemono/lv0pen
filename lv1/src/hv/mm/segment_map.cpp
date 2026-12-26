#define SO_HASH_SWAP_ASM
#include "so_hash.h"
#include "lpar.h"
#include "logger.h"
#include "memory_region.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

extern const u32 g_so_key_bits;

static inline u64 fetch_add(u64 *p, u64 d)
{
    u64 old, sum;
    __asm__ volatile("1: ldarx %0,0,%2\n\tadd %1,%0,%3\n\tstdcx. %1,0,%2\n\tbne- 1b"
                     : "=&r"(old), "=&r"(sum) : "r"(p), "r"(d) : "cr0", "memory");
    return old;
}

static inline u32 key_hash(u64 key)
{
    int shift = (key >> 42) & 0x3F;
    u64 index = key;
    if (shift != 0) {
        if (shift > 42)
            index = 0;
        else
            index = (key >> shift) & (((u64)1 << (48 - shift)) - 1);
    }
    return (u32)index & ~g_so_key_bits;
}

static inline so_position locate(so_hash *t, u32 h, u32 rkey)
{
    return t->find(t->bucket(h, true), rkey);
}

extern addr_map *g_segment_map;

#define ADDR_MAP_STEP                           \
    switch (so_iterator_next(&pos)) {           \
    case 0:                                     \
        continue;                               \
    case 2:                                     \
        goto restart;                           \
    default:                                    \
        return rc;                              \
    }

long addr_map::remove(u64 *key)
{
    u32 h = key_hash(*key);
    u32 rkey = reverse_bits(h) | 1;
    long rc = 3;
    so_position pos = locate(this, h, rkey);
    if (pos.link == 0)
        return 3;
    for (;;) {
        addr_node *n = (addr_node *)(pos.cur & ~1UL);
        if (n == 0 || n->so_node::m_key > rkey)
            return rc;
        u64 next = n->m_next;
        int marked = next & 1;
        if (marked && cas64(pos.link, (u64)n, next & ~1UL) == (u64)n) {
            n->release();
            pos = locate(this, h, rkey);
            continue;
        }
        if (n->so_node::m_key != rkey)
            ADDR_MAP_STEP
        u64 ek = n->m_entry.m_key;
        u64 kk = *(volatile u64 *)key;
        if (ek != kk)
            ADDR_MAP_STEP
        {
            u64 cur = n->m_next;
            u64 succ = cur & ~1UL;
            if (cur != (succ | 1)) {
                if (cas64(&n->m_next, cur, succ | 1) != cur) {
                    pos = locate(this, h, rkey);
                    continue;
                }
                rc = 0;
            }
            if (cas64(pos.link, (u64)n, succ) == (u64)n) {
                n->release();
                removed();
                return rc;
            }
            pos = locate(this, h, rkey);
            continue;
        }
    restart:
        pos = locate(this, h, rkey);
    }
}

addr_entry *addr_map::find(u64 *key)
{
    u32 h = key_hash(*key);
    u32 rkey = reverse_bits(h) | 1;
    so_position pos = so_hash::find(bucket(h, true), rkey);
    if (pos.link == 0)
        return 0;
    for (;;) {
        addr_node *n = (addr_node *)(pos.cur & ~1UL);
        if (n == 0 || n->so_node::m_key > rkey)
            return 0;
        u64 next = n->m_next;
        int marked = next & 1;
        if (!marked || cas64(pos.link, (u64)n, next & ~1UL) != (u64)n) {
            if (n->so_node::m_key == rkey) {
                u64 ek = n->m_entry.m_key;
                u64 kk = *(volatile u64 *)key;
                if (ek == kk)
                    return &n->m_entry;
            }
            switch (so_iterator_next(&pos)) {
            case 0:
                continue;
            case 2:
                goto restart;
            default:
                return 0;
            }
        }
        n->release();
        pos = so_hash::find(bucket(h, true), rkey);
        continue;
    restart:
        pos = so_hash::find(bucket(h, true), rkey);
    }
}

static inline void unlock(spin_lock::guard &g)
{
    __asm__ volatile("lwsync" ::: "memory");
    g.m_lock->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr) : "memory");
}

static inline void relock(spin_lock::guard &g)
{
retry:
    if (__builtin_expect(spin_lock::disable_and_swap(&g.m_lock->m_word) != 0, 0)) {
        __asm__ volatile("mtmsrd %0,1" : : "r"(g.m_msr));
        __asm__ volatile("mr 1,1");
        while (__builtin_expect(g.m_lock->m_word != 0, 0))
            ;
        __asm__ volatile("mr 2,2");
        goto retry;
    }
}

memory_region *segment_map::get(u64 key, bool raw)
{
    addr_entry *n = m_map.find(&key);
    memory_region *o = 0;
    if (n != 0) {
        o = (memory_region *)n->m_value.get();
        if (o != 0 && __builtin_expect(!raw, 1)) {
            spin_lock::guard guard(&o->m_lock);
            while (o->m_done < o->m_end) {
                unlock(guard);
                o->settle(o->m_end);
                relock(guard);
            }
            if (!o->accessible(m_lpar))
                o = 0;
        }
    }
    return o;
}

memory_region *segment_map::get_containing(u64 address, bool raw)
{
    u32 shift = (address >> 42) & 0x3F;
    u64 mask = (u64)-1 << 42;
    if (shift != 0)
        mask = (u64)-1 << shift;
    u64 base = address & mask;
    memory_region *o = get(base, raw);
    if (o != 0 && __builtin_expect(base + o->m_size <= address, 1))
        o = 0;
    return o;
}

int addr_map::insert(u64 *key, ref<auto_release_object> *value)
{
    u32 h = key_hash(*key);
    u32 rkey = reverse_bits(h) | 1;
    so_position pos;
    for (;;) {
        do
            pos = so_hash::find(bucket(h, false), rkey);
        while (pos.link == 0);
        for (;;) {
            addr_node *n = (addr_node *)(pos.cur & ~1UL);
            if (n == 0 || rkey < n->so_node::m_key) {
                addr_node *e = new (std::nothrow) addr_node;
                if (e == 0)
                    return 1;
                e->m_next = (u64)n;
                e->so_node::m_key = rkey;
                e->m_entry.m_key = *key;
                e->m_entry.m_value = value->get();
                if (cas64(pos.link, pos.cur, (u64)e) == pos.cur) {
                    e->add_ref();
                    added();
                    return 0;
                }
                break;
            }
            if (rkey == n->so_node::m_key && n->m_entry.m_key == *key)
                return 4;
            int r = so_iterator_next(&pos);
            if (r < 0 || r > 2)
                return 3;
            if (r == 2)
                break;
        }
    }
}

void addr_map_init()
{
    addr_map *m = new (std::nothrow) addr_map;
    g_segment_map = m;
    if (m == 0 || m->m_status != 0)
        configuration_error("memory_shortage");
}

void segment_map::set(u64 key, auto_release_object *o)
{
    m_map.find(&key)->m_value = o;
}

void segment_map::remove(u64 key)
{
    addr_entry *n = m_map.find(&key);
    if (n != 0) {
        n->m_value = 0;
        m_map.remove(&key);
    }
}

u64 segment_map::allocate(u64 *status, u64 size, u64, u64, bool fixed)
{
    if (*status != 0)
        return -1;
    if (size > (u64)1 << 42) {
        *status = 0x62F67B35EFA59C02UL;
        return -1;
    }
    if (fixed) {
        u64 key = 0;
        ref<auto_release_object> none;
        int rc = m_map.insert(&key, &none);
        if (rc == 1) {
            *status = 1;
            return -1;
        }
        if (rc == 0)
            return 0;
        *status = rc == 4 ? 0x62F67B35EFA59C03UL : 9;
        return -1;
    }
    int shift;
    u64 count;
    if (size <= 0xFFF) {
        shift = 12;
        count = (u64)1 << 30;
    } else {
        shift = 64 - cntlzd(size - 1);
        count = (u64)1 << (42 - shift);
        if (count == 0) {
            *status = 0x62F67B35EFA59C01UL;
            return -1;
        }
    }
    u64 key = -1;
    u64 tries = 0;
    int rc;
    for (;;) {
        u64 index = fetch_add(&m_next, 1);
        key = ((index & (count - 1)) << shift) | ((u64)shift << 42);
        tries++;
        ref<auto_release_object> none;
        rc = m_map.insert(&key, &none);
        if (rc != 4)
            break;
        if (count <= tries) {
            *status = 0x62F67B35EFA59C01UL;
            return -1;
        }
    }
    *status = rc;
    if (rc != 0)
        return -1;
    return key;
}

segment_map::segment_map(u64 *status, lpar *p) : m_lpar(p), m_next(1)
{
    addr_map *m = &m_map;
    if (*status == 0)
        *status = m->m_status;
    m_node = 0;
    lf_node *n = lf_of(new (sizeof(partition_method<segment_map>))
        partition_callback_node(&p->m_callbacks, (partition_method<segment_map> *)0, this,
                                &segment_map::on_partition));
    m_node = n;
    bool failed = n == 0;
    bool unset = failed;
    if (__builtin_expect(unset && *status == 0, 1))
        *status = 1;
}

void segment_map::on_partition(lpar *, int)
{
    if (m_lpar->m_state <= 2)
        return;
    m_lpar->m_callbacks.remove(m_node);
    m_node = 0;
    so_node *n;
    while ((n = m_map.first()) != 0) {
        addr_node *e = (addr_node *)n;
        e->m_entry.m_value = 0;
        m_map.remove(&e->m_entry.m_key);
    }
}

void segment_map::clear(u64 key)
{
    addr_entry *n = m_map.find(&key);
    if (__builtin_expect(n != 0, 1))
        n->m_value = 0;
}

segment_map::~segment_map()
{
    if (m_node != 0)
        m_lpar->m_callbacks.remove(m_node);
}
