#define MEMORY_REGION_OWN_SEGMENTS_OF
#include "memory_region.h"
#include "event_port.h"
#include "linear_table.h"
#include "loader_param.h"
#include "section.h"
#include "cellos_std.h"

#define LV1_ILLEGAL_PARAMETER   (-17)
#define LV1_DENIED_BY_POLICY    (-8)

#define SEGMENT_GOING           0x997997D2B58E3C01UL
#define SEGMENT_NO_ACCESS       0x997997D2B58E3C02UL
#define SEGMENT_NO_SPACE        0x62F67B35EFA59C01UL

struct hv_thread_state {
    char pad0[0x520];
    u64 number;
    char pad528[0x540 - 0x528];
    u64 regs[8];
};
extern __thread hv_thread_state t_hv_thread;

class segment_manager {
public:
    memory_region *find(u64 address, int nowait);
    u64 allocate(u64 *status, u64 size, long page_shift, u64 a, u64 b);
    void insert(u64 address, memory_region *s);
};
segment_manager *partition_segments(lpar *p);

class partition_table : public linear_table_detail::table {
};
extern partition_table *g_partitions __asm__("g_partition_table");

extern char g_physical_segment_kind[];

class physical_segment : public memory_region {
public:
    u64 m_base;

    physical_segment(u64 *status, lpar *p, u64 size, int shift, u64 base);
    ~physical_segment();
    bool accessible(lpar *p);
    u64 query(lpar *p, u64 address, int access, bool write, u64 *real);
    u32 rights(lpar *p, u64 offset);
    u64 real_address(lpar *p, u64 address, u64 *real);
};

struct lock_guard {
    u32 *m_word;
    u32 m_msr;
    bool m_held;
};

struct hv_gate {
    u64 pad;

    inline hv_gate();
    inline ~hv_gate();
};

struct segment_ref {
    memory_region *m_segment;
};
struct segment_guard {
    segment_ref m_ref;
    lock_guard m_lock;

    inline segment_guard(memory_region *s, bool wait);
    inline ~segment_guard();
};

long unlikely_(bool b);
long likely_(bool b);

void sync_lwsync()
{
    __asm__ volatile("lwsync" ::: "memory");
}

u64 get_msr()
{
    u64 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    return msr;
}

void set_msr(u64 v)
{
    __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(v & 0xffff) : "memory");
}

void gate_msr_on()
{
    set_msr(-1);
}

void gate_msr_off()
{
    set_msr(0);
}

void low_priority()
{
    __asm__ volatile("mr 1,1");
}

void normal_priority()
{
    __asm__ volatile("mr 2,2");
}

void unlock_word(u32 *word, u32 msr)
{
    sync_lwsync();
    *word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
}

void lock_guard_release(lock_guard *g)
{
    unlock_word(g->m_word, g->m_msr);
    g->m_held = false;
}

bool lock_guard_held(lock_guard *g)
{
    return g->m_held;
}

section_list *current_sections()
{
    return t_sections;
}

char *segment_kind(memory_region *s)
{
    return s->m_class_name;
}

u64 segment_address(memory_region *s)
{
    return s->m_key;
}

int segment_access(memory_region *s)
{
    return s->m_page_shift;
}

u32 *segment_lock_word(memory_region *s)
{
    return (u32 *)&s->m_lock.m_word;
}

bool segment_busy(memory_region *s)
{
    return s->m_done < s->m_end;
}

bool segment_detached(memory_region *s)
{
    return s->m_dying;
}

lpar *current_partition()
{
    return t_partition;
}

u64 *hv_thread_reg(hv_thread_state *t, int i)
{
    return &t->regs[i];
}

u64 hv_thread_number(hv_thread_state *t)
{
    return t->number;
}

bool physical_segment::accessible(lpar *)
{
    return !segment_detached(this);
}

u64 physical_segment::real_address(lpar *, u64 address, u64 *real)
{
    *real = m_base + address;
    return 0;
}

u64 bit(int n)
{
    return 1UL << n;
}

u64 make_status(int code, int a, int b, int c, int d)
{
    u64 st = (u32)code;
    if (a != 0)
        st |= bit(a + 31);
    if (b != 0)
        st |= bit(b + 31);
    if (c != 0)
        st |= bit(c + 31);
    if (d != 0)
        st |= bit(d + 31);
    return st;
}

u64 table_bucket_offset(linear_table_detail::table *t, int i)
{
    if (i != 0)
        return bit(t->shift + i - 1);
    return 0;
}

u64 table_bucket_size(linear_table_detail::table *t, int i)
{
    return bit(i == 0 ? t->shift : t->shift + i - 1);
}

u64 table_last_id(linear_table_detail::table *t)
{
    return table_bucket_offset(t, t->count - 1) + table_bucket_size(t, t->count - 1) - 1;
}

bool table_holds(linear_table_detail::table *t, u64 id)
{
    return table_last_id(t) >= id;
}

void unused_id(const u64 &)
{
}

bool table_in_range(partition_table *t, u64 id)
{
    return table_holds(t, id);
}

u64 misalignment(u64 v, u64 align)
{
    u64 a = align;
    return v & (a - 1);
}

hv_thread_state *hv_thread_of(hv_thread_state *t)
{
    return t;
}

hv_thread_state *current_hv_thread()
{
    return hv_thread_of(&t_hv_thread);
}

u64 page_size(u64 shift)
{
    return 1UL << shift;
}

physical_segment *physical_segment_of(memory_region *s)
{
    return (physical_segment *)s;
}

void segment_guard_release(segment_guard *g)
{
    lock_guard_release(&g->m_lock);
}

void *identity_a(void *p)
{
    return p;
}

void *identity_b(void *p)
{
    return p;
}

char *physical_segment_kind()
{
    return g_physical_segment_kind;
}

bool is_physical_segment(memory_region *s)
{
    return segment_kind(s) == physical_segment_kind();
}

void unused_size(const bool &)
{
}

u64 physical_segment::query(lpar *p, u64 address, int access, bool write, u64 *real)
{
    unused_size(write);
    if (accessible(p) != true)
        return SEGMENT_GOING;
    if (segment_access(this) < access)
        return SEGMENT_NO_ACCESS;
    *real = m_base + address;
    return 0;
}

void unused_partition(lpar *const &)
{
}

u32 physical_segment::rights(lpar *p, u64 offset)
{
    unused_partition(p);
    unused_id(offset);
    return 3;
}

int count_leading_zeros(u64 v)
{
    int n;
    __asm__("cntlzd %0,%1" : "=r"(n) : "r"(v));
    return n;
}

int log2_floor(u64 v)
{
    return 63 - count_leading_zeros(v);
}

int table_bucket_index(linear_table_detail::table *t, u64 id)
{
    return bit(t->shift) <= id ? log2_floor(id) - t->shift + 1 : 0;
}

char *slots_get(char **slots)
{
    return *slots;
}

char *bucket_slots(char **slots)
{
    return slots_get(slots);
}

void **bucket_slot_internal(linear_table_detail::bucket *b, u64 i)
{
    return (void **)(bucket_slots((char **)&b->slots) + b->stride * i);
}

void **bucket_slot(linear_table_detail::bucket *b, u64 i)
{
    return bucket_slot_internal(b, i);
}

void *slot_value(void **slot)
{
    return *slot;
}

void *slot_get(void **slot)
{
    return slot_value(slot);
}

segment_manager *segments_internal(lpar *p)
{
    return partition_segments(p);
}

segment_manager *segments_of(lpar *p)
{
    return segments_internal(p);
}

void segment_guard_set(segment_ref *g, memory_region *s)
{
    g->m_segment = s;
}

void unused_guard(segment_ref *)
{
}

struct bucket_ref {
    linear_table_detail::bucket *m_ptr;
};
struct bucket_holder : bucket_ref {
};

linear_table_detail::bucket *ref_value(bucket_ref *r)
{
    return r->m_ptr;
}

linear_table_detail::bucket *ref_get(bucket_ref *r)
{
    return ref_value(r);
}

linear_table_detail::bucket *ref_ptr(bucket_holder *r)
{
    return ref_get(r);
}

linear_table_detail::bucket *bucket_of(bucket_holder *r)
{
    return ref_ptr(r);
}

struct iosys_unit_object;
void iosys_unit_first(iosys_unit_object *)
{
}

physical_segment::~physical_segment()
{
}

physical_segment::physical_segment(u64 *status, lpar *p, u64 size, int shift, u64 base)
    : memory_region(status, p, physical_segment_kind(),
              segments_of(p)->allocate(status, size, shift, 0, 0),
              size, shift, 0x8000000000000000UL)
{
    m_base = base;
}

long unlikely_(bool b)
{
    return b;
}

u64 time_base()
{
    u64 tb = 0;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (unlikely_((u32)tb == 0));
    return tb;
}

long likely_(bool b)
{
    return b;
}

void section_push(section_list *l, section_record *r)
{
    u64 tb = time_base();
    section_record *first = l->first;
    l->first = r;
    r->next = first;
    r->time = tb;
    if (likely_(first == 0))
        l->oldest = tb;
}

void section_enter()
{
    section_push(current_sections(), &t_section);
}

hv_gate::hv_gate()
{
    sub_27A0(1);
    section_enter();
    gate_msr_on();
}

void section_remove(section_list *l, section_record *r)
{
    section_record *prev = 0;
    prev = (section_record *)l;
    while (unlikely_(prev->next != r))
        prev = prev->next;
    prev->next = r->next;
    section_record *next = prev->next;
    if (likely_(next == 0))
        l->oldest = prev->time;
}

void section_leave()
{
    section_remove(current_sections(), &t_section);
}

void lock_word(u32 *word, u32 msr)
{
    for (;;) {
        u32 old = 0;
        __asm__ volatile("li 0,1\n\tmtmsrd 0,1\n1:\tlwarx %0,0,%1\n\tstwcx. 0,0,%1\n\tbne- 1b"
                         : "=&r"(old) : "r"(word) : "r0", "cr0");
        if (likely_(old == 0))
            return;
        __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
        low_priority();
        while (unlikely_(*(volatile u32 *)word != 0))
            ;
        normal_priority();
    }
}

void lock_guard_init(lock_guard *g, u32 *word)
{
    g->m_word = word;
    g->m_msr = 0;
    g->m_held = true;
    g->m_msr = get_msr();
    u32 msr = g->m_msr;
    lock_word(word, msr);
}

void lock_guard_acquire(lock_guard *g)
{
    g->m_held = true;
    lock_word(g->m_word, g->m_msr);
}

void lock_guard_exit(lock_guard *g)
{
    if (likely_(lock_guard_held(g)))
        unlock_word(g->m_word, g->m_msr);
}

segment_guard::~segment_guard()
{
    lock_guard_exit(&m_lock);
    unused_guard(&m_ref);
}

void **table_slot_internal(linear_table_detail::table *t, u64 id)
{
    if (likely_(table_holds(t, id))) {
        int i = table_bucket_index(t, id);
        linear_table_detail::bucket *b = bucket_of((bucket_holder *)&t->buckets[i]);
        if (likely_(b != 0))
            return bucket_slot(b, id - table_bucket_offset(t, i));
    }
    return 0;
}

void **table_slot(linear_table_detail::table *t, u64 id)
{
    return table_slot_internal(t, id);
}

void **table_at(partition_table *t, u64 id)
{
    return table_slot(t, id);
}

long nonzero(u64 v)
{
    return v != 0;
}

void section_exit()
{
    section_leave();
    sub_10A4();
}

hv_gate::~hv_gate()
{
    gate_msr_off();
    section_exit();
}

void segment_wait(memory_region *s)
{
    s->settle(s->m_end);
}

void segment_wait_idle(memory_region *s, lock_guard *l)
{
    while (segment_busy(s)) {
        lock_guard_release(l);
        segment_wait(s);
        lock_guard_acquire(l);
    }
}

segment_guard::segment_guard(memory_region *s, bool wait)
{
    segment_guard_set(&m_ref, s);
    lock_guard_init(&m_lock, segment_lock_word(s));
    if (wait)
        segment_wait_idle(s, &m_lock);
}

u64 unmap_physical(int arg, lpar *p, u64 address)
{
    segment_manager *m = segments_of(p);
    memory_region *s = m->find(address, 0);
    if (s == 0)
        return make_status(LV1_NO_ENTRY, arg + 1, 0, 0, 0);
    if (is_physical_segment(s) != true)
        return make_status(LV1_DENIED_BY_POLICY, arg + 1, 0, 0, 0);
    physical_segment *ps = physical_segment_of(s);
    segment_guard g(ps, true);
    switch ((u64)ps->release_by((region_guard *)&g)) {
    case 0:
        return make_status(0, 0, 0, 0, 0);
    case 7:
    case SEGMENT_GOING:
        segment_guard_release(&g);
        return make_status(LV1_NO_ENTRY, arg + 1, 0, 0, 0);
    default:
        return make_status(LV1_INTERNAL_ERROR, 0, 0, 0, 0);
    }
}

u64 lv1_unmap_physical_address_region(u64 address)
{
    hv_gate gate;
    if (address > 0x3FFFFFFFFFFFFFFFUL)
        return make_status(LV1_ILLEGAL_PARAMETER, 1, 0, 0, 0);
    return unmap_physical(0, current_partition(), address);
}

int physical_range_allowed(u64 address, u64 size)
{
    loader_param_table *lp = loader_params();
    u64 allow = mmio_map_allow(lp);
    if (nonzero(allow & 1))
        if (address > 0x27FFFFFFFFFUL && address + size <= 0x287FFFFFFFFUL)
            return 1;
    if (nonzero(allow & 2))
        if (address > 0x23FFFFFFFFFUL && address + size <= 0x247FFFFFFFFUL)
            return 1;
    return 0;
}

bool physical_range_allowed_test(u64 address, u64 size) __asm__("_Z22physical_range_allowedyy");

u64 map_physical(int arg, lpar *p, u64 address, u64 shift, u64 size, u64 *out, bool internal)
{
    if (shift < 12 || shift > 28)
        return make_status(LV1_ILLEGAL_PARAMETER, arg + 2, 0, 0, 0);
    if (hv_thread_number(current_hv_thread()) == 114 && internal == true)
        return make_status(0, 0, 0, 0, 0);
    if ((bool)misalignment(size, page_size(shift)))
        return make_status(LV1_ILLEGAL_PARAMETER, arg + 2, arg + 3, 0, 0);
    if (internal == false && size != 0 && !physical_range_allowed_test(address, size))
        return make_status(LV1_ILLEGAL_PARAMETER, arg + 1, 0, 0, 0);
    u64 status = 0;
    physical_segment *s = new (std::nothrow) physical_segment(&status, p, size, shift, address);
    if (s == 0)
        status = 1;
    switch (status) {
    case 0:
        segments_of(p)->insert(segment_address(s), s);
        *out = segment_address(s);
        return make_status(0, 0, 0, 0, 0);
    case 1:
    case SEGMENT_NO_SPACE:
        return make_status(LV1_RESOURCE_SHORTAGE, 0, 0, 0, 0);
    default:
        return make_status(LV1_INTERNAL_ERROR, 0, 0, 0, 0);
    }
}

u64 lv1_map_physical_address_region(u64 address, u64 shift, u64 size)
{
    hv_gate gate;
    return map_physical(0, current_partition(), address, shift, size,
                        hv_thread_reg(current_hv_thread(), 1), false);
}

bool table_free(partition_table *t, u64 id)
{
    return t->is_available(id);
}

lpar *find_partition(u64 id)
{
    return table_in_range(g_partitions, id) && !table_free(g_partitions, id)
        ? (lpar *)slot_get(table_at(g_partitions, id)) : 0;
}

u64 unmap_partition_physical(u64 lpar, u64 address)
{
    class lpar *p = find_partition(lpar);
    if (p == 0)
        return make_status(LV1_NO_ENTRY, 1, 0, 0, 0);
    return unmap_physical(1, p, address);
}

u64 map_partition_physical(u64 lpar, u64 address, u64 shift, u64 size, u64 *out)
{
    class lpar *p = find_partition(lpar);
    if (p == 0)
        return make_status(LV1_NO_ENTRY, 1, 0, 0, 0);
    return map_physical(1, p, address, shift, size, out, true);
}

struct physical_segment_hvcall {
    u64 number;
    void *handler;
};
physical_segment_hvcall g_hvcall_114 __attribute__((section(".lv1.hvcall_records"))) =
    { 114, identity_a((void *)lv1_map_physical_address_region) };
physical_segment_hvcall g_hvcall_115 __attribute__((section(".lv1.hvcall_records"))) =
    { 115, identity_b((void *)lv1_unmap_physical_address_region) };
extern u64 g_iosys_unit_count;
extern iosys_unit_object g_iosys_unit_object;
struct iosys_unit {
    __attribute__((always_inline)) iosys_unit()
    {
        if (++g_iosys_unit_count == 1)
            iosys_unit_first(&g_iosys_unit_object);
    }
};
static iosys_unit s_iosys_unit;
