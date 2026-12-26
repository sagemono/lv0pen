#define STORAGE_MANAGER_UNIT
#include "iosys_storage.h"
#include "loader_param.h"
#include "cellos_std.h"
#include "iosys_patac.h"

void create_bus_nodes_id(u64 bus, u64 id, u64 type, u64 num_dev);
void create_dev_nodes(u64 bus, u64 dev, u64 id, u64 type);
int iosys_create_node_by_keys(u64 v0, u64 v1, const char *key, u64 index, ...);
void create_intr_node(u64 bus, u64 dev, u64 intr, u64 type, u64 value);

void sub_287A54();
extern u32 g_encdec_state;

struct lpar_repository_name {
    u64 id[4];

    lpar_repository_name(u64 a, u64 b, u64 c, u64 d)
    {
        u64 t[4] = { a, b, c, d };
        memcpy(id, t, sizeof id);
    }
};
struct lpar_repository_value {
    unsigned int lock;
    u64 data[2];

    lpar_repository_value() : lock(0) { memset(data, 0, sizeof data); }
};
u64 lpar_repository_get(u64 lpar, lpar_repository_name *n, lpar_repository_value *v,
                        int lock);

extern u64 g_iosys_unit_count;

static inline u64 try_set(u64 *p)
{
    u64 old;
    __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(old) : "r"(p), "r"(0UL), "r"(1UL) : "cr0", "memory");
    return old;
}

namespace {
struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};
iosys_unit s_iosys_unit;
}

int storage_manager::create_repository_nodes()
{
    if (try_set(&m_repository_once) != 0)
        return 0;
    for (u64 i = 0; i < 7; i++) {
        lpar_repository_name n(0x62757300, 0x6465760000000000UL + i, 1, 0);
        lpar_repository_value v;
        if (lpar_repository_get(1, &n, &v, 0) == 0)
            continue;
        create_dev_nodes(4, i, i, 32);
        create_intr_node(4, i, 0, 2, 0);
        iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "blk_size", 0, 0);
        iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "n_blocks", 0, 0);
        iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "port", 0, 0);
        iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "meddling", 0, 0);
        iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "hosttype", 0, 0);
        for (u64 k = 0; k < 8; k++) {
            iosys_create_node_by_keys(k, 0xDEADBEEF, "bus", 4, "dev", i, "region", k, "id", 0, 0);
            iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "region", k, "start", 0, 0);
            iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "region", k, "size", 0, 0);
            iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "region", k, "crypto", 0, 0);
        }
        iosys_create_node_by_keys(0, 0xDEADBEEF, "bus", 4, "dev", i, "n_regs", 0, 0);
    }
    create_bus_nodes_id(4, 4, 5, 0);
    return 0;
}

int storage_manager::repository_ready()
{
    create_repository_nodes();
    m_repository_ready = true;
    return 0;
}

long storage_manager::notify_all(u64 event)
{
    return m_host.notify(4, ~1UL, event, ~0UL);
}

int storage_manager::close(u64 lpar)
{
    for (int i = 0; i < 7; i++) {
        storage_device *d = *(storage_device **)((char *)m_listeners + i * 8);
        if (d != 0)
            d->cancel_request(lpar);
    }
    return m_host.close(lpar);
}

int storage_manager::update_repository(u64 dev)
{
    if (dev != ~1UL) {
        create_repository_nodes();
        storage_device *d = m_devices[dev];
        d->get_type();
        u64 index = d->m_repository_index;
        create_dev_nodes(4, index, dev, d->get_type());
        create_intr_node(4, d->m_repository_index, 0, 2, 0);
        d->m_regions->update();
        iosys_create_node_by_keys(d->m_blk_size, 0, "bus", 4, "dev", d->m_repository_index, "blk_size", 0, 0);
        iosys_create_node_by_keys(d->m_n_blocks, 0, "bus", 4, "dev", d->m_repository_index, "n_blocks", 0, 0);
        iosys_create_node_by_keys(d->get_port(), 0, "bus", 4, "dev", d->m_repository_index, "port", 0, 0);
        iosys_create_node_by_keys(d->get_meddling(), 0, "bus", 4, "dev", d->m_repository_index, "meddling", 0, 0);
        iosys_create_node_by_keys(d->get_hosttype(), 0, "bus", 4, "dev", d->m_repository_index, "hosttype", 0, 0);
        create_bus_nodes_id(4, 4, 5, m_device_count);
        __asm__ volatile("lwsync" ::: "memory");
        d->get_type();
        d->get_port();
    }
    return 0;
}

void storage_manager::stop_listeners()
{
    for (int i = 0; i < 7; i++) {
        storage_device *d = *(m_listeners + i);
        if (d != 0) {
            d->get_type();
            d->v27();
        }
    }
}

storage_manager::~storage_manager()
{
    for (int i = 0; i < 2; i++)
        if (m_encdec[i] != 0)
            m_encdec[i]->shutdown();
}

storage_manager::storage_manager()
    : m_host(this, ~0UL), m_vflash_id(-1), m_device_count(0), m_repository_ready(false), m_repository_once(0),
      m_listener_count(0), m_flash_ext_a(0), m_flash_ext_b(0)
{
    storage_device *(&d)[7] = m_devices;
    d[0] = 0;
    d[1] = 0;
    d[2] = 0;
    d[3] = 0;
    d[4] = 0;
    d[5] = 0;
    d[6] = 0;
    storage_device *(&l)[7] = m_listeners;
    l[0] = 0;
    l[1] = 0;
    l[2] = 0;
    l[3] = 0;
    l[4] = 0;
    l[5] = 0;
    l[6] = 0;
    pata_port *(&e)[2] = m_encdec;
    e[0] = 0;
    e[1] = 0;
    u64 v;
    if ((unsigned char)loader_param_get(loader_params(), "sys.flash.ext", &v)) {
        u64 lo = v & 1, hi = v & 2;
        if (lo == 0)
            m_flash_ext_a = 1;
        else if (hi == 0)
            m_flash_ext_b = 1;
    }
}

void storage_manager::init_encdec()
{
    sub_287A54();
    initialize_starship();
    pata_port **p = m_encdec;
    for (u64 i = 0; i < 2; i++) {
        u64 v;
        *(volatile u32 *)&g_encdec_state = 0;
        if (create_pata_port(i, &g_encdec_state, &v) == 0)
            *p = (pata_port *)v;
        p++;
    }
}

int storage_manager::add_listener(storage_device *d)
{
    spin_lock::guard g(&m_listeners_lock);
    if (m_listener_count > 6)
        return -2;
    m_listeners[m_listener_count] = d;
    d->get_type();
    m_listener_count++;
    return 0;
}

void storage_manager::broadcast(u64 arg)
{
    storage_device *list[7];
    __builtin_memset(list, 0, sizeof list / sizeof list[0]);
    u64 n = 0;
    {
        spin_lock::guard g(&m_listeners_lock);
        for (int i = 0; i < 7; i++)
            if (m_listeners[i] != 0)
                list[n++] = m_listeners[i];
    }
    if (n == 0)
        return;
    storage_device *last = 0;
    for (u64 j = 0; j != n; j++) {
        storage_device *d = list[j];
        if (d == 0)
            continue;
        if (d->get_type() == 255)
            last = d;
        else
            d->confirm_close(arg);
        d->get_type();
    }
    if (last != 0) {
        last->confirm_close(arg);
        last->get_type();
    }
}

int storage_manager::add_device(storage_device *d, u64 dev)
{
    if (dev > 6)
        return -2;
    {
        spin_lock::guard g(&m_devices_lock);
        m_devices[dev] = d;
        d->get_type();
        d->m_repository_index = m_device_count++;
    }
    if (m_repository_ready) {
        create_repository_nodes();
        create_bus_nodes_id(4, 4, 5, m_device_count);
        u64 index = d->m_repository_index;
        create_dev_nodes(4, index, dev, d->get_type());
        create_intr_node(4, d->m_repository_index, 0, 2, 0);
        iosys_create_node_by_keys(d->m_blk_size, 0, "bus", 4, "dev", d->m_repository_index, "blk_size", 0, 0);
        iosys_create_node_by_keys(d->m_n_blocks, 0, "bus", 4, "dev", d->m_repository_index, "n_blocks", 0, 0);
        iosys_create_node_by_keys(d->get_port(), 0, "bus", 4, "dev", d->m_repository_index, "port", 0, 0);
        iosys_create_node_by_keys(d->get_meddling(), 0, "bus", 4, "dev", d->m_repository_index, "meddling", 0, 0);
        iosys_create_node_by_keys(d->get_hosttype(), 0, "bus", 4, "dev", d->m_repository_index, "hosttype", 0, 0);
    }
    if (m_flash_ext_a == 1 && d->get_type() == 0 && d->get_port() == 2) {
        if (d->m_regions->has_flash_region())
            d->m_redirect->activate();
        else
            m_host.notify(4, ~1UL, 14, ~0UL);
    }
    if (m_flash_ext_b == 1 && d->get_type() == 14 && d->m_regions->has_flash_region())
        d->m_redirect->activate();
    d->get_type();
    m_host.notify(4, dev, d->get_type(), d->get_port());
    if (!d->m_announced) {
        d->m_announced = true;
        __asm__ volatile("lwsync" ::: "memory");
        m_host.notify_added(4, d->m_id, d->get_type(), d->get_port());
    }
    return 0;
}
