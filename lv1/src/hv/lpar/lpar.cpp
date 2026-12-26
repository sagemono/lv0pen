#define LPAR_UNIT
#include "lpar.h"
#include "cpu.h"
#include "unit_counter.h"
#include "addr_pair.h"

lf_list g_partition_callbacks;
static iosys_unit s_iosys_unit;

static inline void release_early(spin_lock::lock &g)
{
    spin_lock *l = g.m_lock;
    u32 msr = g.m_msr;
    __asm__ volatile("lwsync" ::: "memory");
    l->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
    g.m_held = false;
}

void lpar::release_user()
{
    spin_lock::lock guard(lock());
    if (__builtin_expect(--m_users == 0, 0) && __builtin_expect(m_state == 1, 1)) {
        m_state = 2;
        release_early(guard);
        notify_all(1);
    }
}

long lpar::add_user(spin_lock::lock *held)
{
    if (__builtin_expect(m_state == 1, 0)) {
        held->release();
        notify_all(0);
    } else if (__builtin_expect(m_state == 0, 1)) {
        m_users++;
        return 0;
    }
    return 5;
}

long lpar::start(void *arg)
{
    long rc;
    {
        spin_lock::lock guard(lock());
        rc = 0;
        switch (m_state) {
        case 0:
            m_start_arg = arg;
            m_state = m_users > 0 ? 1 : 2;
            break;
        case 1:
            rc = 5;
            break;
        case 2:
        case 3:
            return 5;
        case 4:
            return 7;
        }
    }
    notify_all(0);
    return rc;
}

void lpar::destroy()
{
    notify_all(2);
    notify_all(3);
    u64 id = 1;
    u64 found;
    for (; m_objects.find_allocated_slot(id, &found) == 0; id = found + 1) {
        if (m_objects.at(found) != 0) {
            auto_release_object *o =
                swap_pointer((auto_release_object **)&m_objects.at(found), (auto_release_object *)0);
            if (o != 0)
                o->release();
        }
    }
    auto_release_object *o =
        swap_pointer((auto_release_object **)&g_partition_table->at(m_entry.m_id), (auto_release_object *)0);
    if (o != 0)
        o->release();
}

long lpar::stop()
{
    long rc;
    {
        spin_lock::lock guard(lock());
        rc = 0;
        switch (m_state) {
        case 0:
        case 1:
            return 5;
        case 2:
            m_state = 3;
            break;
        case 3:
            rc = 7;
            break;
        case 4:
            return 7;
        }
    }
    destroy();
    return rc;
}

lpar_object::lpar_object(u64 *status, char *cls, lpar *owner, u64 id)
    : m_class(cls), m_owner(owner), m_entry(status, &owner->m_objects, id)
{
    lf_node *n = lf_of(new (sizeof(partition_method<lpar_object>))
        partition_callback_node(&owner->m_callbacks, (partition_method<lpar_object> *)0, this, &lpar_object::on_partition));
    m_node = n;
    if (n == 0 && *status == 0)
        *status = 1;
}

lpar::lpar(u64 *status, u64 id)
    : m_entry(status, g_partition_table, id),
      m_objects(status, 8, 6, std::max(6, real_address_bits()))
{
    m_start_arg = 0;
    m_state = 0;
    m_users = 0;
    m_system = false;
    m_restricted = false;
    if (m_objects.reserve(0) == 0) {
        ref<auto_release_object> none;
        new (&m_objects.at(0)) ref<auto_release_object>(none.get());
    }
    void *data = std::malloc(2832);
    if (data != 0) {
        m_data = data;
        for (lpar_init_hook const *h = g_lpar_ctors; h != g_lpar_ctors_end; h++)
            (*h)(status, this);
    } else {
        *status = 1;
    }
    m_entry.publish(this);
}

lpar_object::~lpar_object()
{
    lf_node *n = m_node;
    if (n != 0)
        m_owner->m_callbacks.remove(n);
}

lpar::~lpar()
{
    address_space_base *base = this;
    void *data = base->m_data;
    if (data != 0) {
        lpar_hook const *h, *end;
        ADDR_PAIR(h, end, g_lpar_dtors, g_lpar_dtors_end);
        for (; h != end; h++)
            (*h)(this);
        base->m_data = 0;
        std::free(data);
    }
    auto_release_object *o = (auto_release_object *)m_objects.at(0);
    if (o != 0)
        o->release();
    m_objects.deallocate(0);
}
