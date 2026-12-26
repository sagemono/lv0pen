#include "ux_storage_region.h"
#include "pmpi.h"
#include "console.h"
#include "cellos_vat.h"

#define STORAGE_DEVICE "../src/UX/Kernel/storage_device.cc"

static struct {
    u8 slot[4][16];
    char bus[16], dev[16], type[16], port[16], id[16], n_regs[16];
    char region[16], size[16], crypto[16], num_dev[16];
} s_repo = {
    { { 0 }, { 0, 0, 0, 0, 0, 0, 0, 1 }, { 0, 0, 0, 0, 0, 0, 0, 2 }, { 0, 0, 0, 0, 0, 0, 0, 3 } },
    "bus", "dev", "type", "port", "id", "n_regs", "region", "size", "crypto", "num_dev",
};
static const char k_blk_size[8] = { 'b', 'l', 'k', '_', 's', 'i', 'z', 'e' };
static const char k_n_blocks[8] = { 'n', '_', 'b', 'l', 'o', 'c', 'k', 's' };

storage_device::storage_device(u64 bus_type, u64 type, u64 port, u64 unit)
{
    m_open_count = 0;
    m_unit = unit;
    m_bus_type = bus_type;
    m_type = type;
    m_port = port;
    m_bus = 0;
    m_bus_id = -1;
    m_index = 0;
    m_num_dev = 0;
    m_dev_id = -1;
    m_block_size = -1;
    m_blocks = -1;
    m_regions = -1;
    m_78 = -1;
    m_buffer = 0;
    m_buffer_dma = 0;
    m_buffer_mem = 0;
    storage_event *e = &m_waiters;
    e->m_prev = e;
    e->m_next = e;
    e->m_thread = 0;
    e->m_status = -1;
    e->m_dev_id = 0;
    e->m_tag = 0;
    e->m_file = 0;
    e->m_cancelled = 0;
}

u64 storage_device::get_kind()
{
    return m_block_size;
}

__attribute__((used)) inline void storage_device::end_turn(storage_event *e)
{
    if (e == 0) {
        e = static_cast<storage_event *>(m_waiters.m_next);
        while (e != &m_waiters && e->m_cancelled)
            e = static_cast<storage_event *>(e->m_next);
        if (e == &m_waiters)
            e = 0;
        if (e == 0)
            return;
    }
    e->unlink();
    delete e;
    storage_event *next = first_waiter();
    if (next != 0)
        next->m_thread->wake(0);
}

__attribute__((used)) inline storage_event::~storage_event()
{
}

bool storage_device::find_device()
{
    ss_channel repo = { 1 };
    const u8 *keys[4] = { s_repo.slot[0], s_repo.slot[1], s_repo.slot[2], s_repo.slot[3] };
    u64 v1[2] = { 0, 0 };
    u64 v2[2] = { 0, 0 };
    if (m_num_dev == 0)
        return false;
    u8 i = 0;
    for (;;) {
        __builtin_memcpy(s_repo.slot[0], s_repo.bus, 8);
        s_repo.slot[0][3] = m_bus;
        __builtin_memcpy(s_repo.slot[1], s_repo.dev, 8);
        s_repo.slot[1][7] = i;
        __builtin_memcpy(s_repo.slot[2], s_repo.type, 8);
        __builtin_memset(s_repo.slot[3], 0, 8);
        if (repo.call(keys, v1) >= 0) {
            __builtin_memcpy(s_repo.slot[2], s_repo.port, 8);
            repo.call(keys, v2);
            if (v1[0] == m_type && v2[0] == m_port)
                break;
        }
        if (++i >= m_num_dev)
            return false;
    }
    m_index = i;
    __builtin_memcpy(s_repo.slot[2], s_repo.id, 8);
    repo.call(keys, v1);
    m_dev_id = v1[0];
    __builtin_memcpy(s_repo.slot[2], k_blk_size, 8);
    repo.call(keys, v1);
    m_block_size = v1[0];
    __builtin_memcpy(s_repo.slot[2], k_n_blocks, 8);
    repo.call(keys, v1);
    m_blocks = v1[0];
    __builtin_memcpy(s_repo.slot[2], s_repo.n_regs, 8);
    repo.call(keys, v1);
    m_78 = 0;
    m_regions = v1[0];
    return true;
}

bool storage_device::get_region(u64 id, u64 *sectors, u64 *access)
{
    ss_channel repo = { 1 };
    const u8 *keys[4] = { s_repo.slot[0], s_repo.slot[1], s_repo.slot[2], s_repo.slot[3] };
    u64 v[2] = { 0, 0 };
    if (m_regions == 0) {
        find_device();
        if (m_regions == 0)
            return false;
    }
    u8 i = 0;
    for (;;) {
        __builtin_memcpy(s_repo.slot[0], s_repo.bus, 8);
        s_repo.slot[0][3] = m_bus;
        __builtin_memcpy(s_repo.slot[1], s_repo.dev, 8);
        s_repo.slot[1][7] = m_index;
        __builtin_memcpy(s_repo.slot[2], s_repo.region, 8);
        s_repo.slot[2][7] = i++;
        __builtin_memcpy(s_repo.slot[3], s_repo.id, 8);
        if (repo.call(keys, v) >= 0 && v[0] == id)
            break;
        if (i >= m_regions)
            return false;
    }
    __builtin_memcpy(s_repo.slot[3], s_repo.size, 8);
    repo.call(keys, v);
    *sectors = v[0];
    __builtin_memcpy(s_repo.slot[3], s_repo.crypto, 8);
    repo.call(keys, v);
    *access = 0;
    if (v[0] != 0)
        *access = 4;
    return true;
}

bool storage_device::find_bus()
{
    ss_channel repo = { 1 };
    const u8 *keys[4] = { s_repo.slot[0], s_repo.slot[1], s_repo.slot[2], s_repo.slot[3] };
    u64 v[2] = { 0, 0 };
    u8 i = 0;
    for (;;) {
        __builtin_memcpy(s_repo.slot[0], s_repo.bus, 8);
        s_repo.slot[0][3] = i;
        __builtin_memcpy(s_repo.slot[1], s_repo.type, 8);
        __builtin_memset(s_repo.slot[2], 0, 8);
        __builtin_memset(s_repo.slot[3], 0, 8);
        if (repo.call(keys, v) >= 0 && v[0] == m_bus_type)
            break;
        if (i++ == 9)
            return false;
    }
    m_bus = i;
    __builtin_memcpy(s_repo.slot[1], s_repo.id, 8);
    repo.call(keys, v);
    m_bus_id = v[0];
    __builtin_memcpy(s_repo.slot[1], s_repo.num_dev, 8);
    repo.call(keys, v);
    m_num_dev = v[0];
    return true;
}

bool storage_device::probe()
{
    if (!find_bus())
        return false;
    return find_device();
}

int storage_device::close()
{
    if (--m_open_count != 0)
        return 0;
    if (pmi_storage_close_device(m_bus_id, m_dev_id) != 0)
        abend("couldn't close the device");
    m_bus_id = -1;
    m_dev_id = -1;
    m_block_size = -1;
    m_blocks = -1;
    m_regions = -1;
    m_78 = -1;
    m_buffer = 0;
    m_buffer_dma = 0;
    return 0;
}

int storage_device::open()
{
    if (!is_open()) {
        if (__builtin_expect(!probe(), 1))
            return 12;
        kernel_lpar_translate(1, m_buffer_mem, &m_buffer);
        int rc = pmi_storage_open_device(m_bus_id, m_dev_id, 0);
        if (rc == -2)
            return 13;
        if (rc != 0)
            return -65535;
        rc = pmi_storage_allocate_dma(m_bus_id, m_dev_id, m_unit, 12, 0, &m_buffer_dma);
        if (rc != 0) {
            int r = rc == -2 ? 13 : -65535;
            pmi_storage_close_device(m_bus_id, m_dev_id);
            return r;
        }
        rc = pmi_storage_map_dma(m_bus_id, m_dev_id, m_buffer_mem, m_buffer_dma, m_unit,
                                 0xE000000000000000UL);
        if (rc != 0) {
            int r = rc == -2 ? 13 : -65535;
            pmi_storage_free_dma(m_bus_id, m_dev_id, m_buffer_dma);
            pmi_storage_close_device(m_bus_id, m_dev_id);
            return r;
        }
        pmi_storage_connect_irq(m_bus_id, m_dev_id, g_interrupt_service_storage->m_outlet, 0);
    }
    m_open_count++;
    return 0;
}

int storage_device::send_command(u64 cmd, u64 in_off, u64 in_len, u64 out_off, u64 out_len)
{
    storage_event *e = first_waiter();
    u64 tag = 0;
    int rc = pmi_storage_send_device_command(m_dev_id, cmd, m_buffer_mem + in_off, in_len,
                                             m_buffer_mem + out_off, out_len, &tag);
    if (rc != 0) {
        UX_ERROR(STORAGE_DEVICE, 700, "pmi_storage_send_device_command result = %d\n", rc);
        return 9;
    }
    e->m_tag = tag;
    if (g_interrupt_service_storage->add(e) != 0)
        UX_ERROR(STORAGE_DEVICE, 710, "resource shortage\n");
    return 0;
}

int storage_device::wait_for_my_turn()
{
    PThread *thread = current_pthread();
    storage_event *e = new (std::nothrow) storage_event;
    if (e == 0)
        return 13;
    e->m_thread = thread;
    e->m_status = -1;
    e->m_tag = 0;
    e->m_file = 0;
    e->m_cancelled = 0;
    e->m_dev_id = m_dev_id;
    bool busy = first_waiter() != 0;
    m_waiters.link_before(e);
    if (!busy)
        return 0;
    int rc = current_pthread()->m_process->m_thread->sleep(0, 0);
    switch (rc) {
    case 0:
        break;
    case 2:
        e->unlink();
        delete e;
        break;
    default:
        UX_ERROR(STORAGE_DEVICE, 491, "unexpected: wait_for_my_turn() wakeup_status = %d\n", rc);
    }
    return rc;
}

storage_device::~storage_device()
{
}

int storage_device::wait_for_request_completed(u64 *status, u8 polled)
{
    if (m_waiters.m_next == &m_waiters)
        return 10;
    storage_event *e = first_waiter();
    if (polled && e->m_status != (u64)-1) {
        *status = e->m_status;
        return 0;
    }
    int rc = pmi_storage_check_request(m_dev_id, e->m_tag, status);
    if (rc == -6) {
        if (!polled && g_interrupt_service_storage->add(e) != 0)
            UX_ERROR(STORAGE_DEVICE, 765, "resource shortage\n");
        int r = current_pthread()->sleep(0, 0);
        if (r == 0) {
            *status = e->m_status;
            return 0;
        }
        if (r == 2) {
            e->m_cancelled = 1;
            end_turn(0);
            return 2;
        }
        UX_ERROR(STORAGE_DEVICE, 802,
                 "unexpected: wait_for_request_completed() wakeup_status = %d\n", r);
        end_turn(e);
        return r;
    }
    if (rc != 0) {
        UX_ERROR(STORAGE_DEVICE, 776, "unexpected: lv1_result = %d\n", rc);
        end_turn(e);
        return 9;
    }
    e->m_status = *status;
    if (polled)
        g_interrupt_service_storage->remove(e);
    return 0;
}

int storage_device::start_write(u64 region, u64 start, u64 end, u64 flags)
{
    storage_event *e = first_waiter();
    u64 bs = m_block_size;
    u64 tag = 0;
    u64 lba = (start & -bs) / bs;
    int rc = pmi_storage_write(m_dev_id, region, lba, ((end + bs - 1) & -bs) / bs - lba, flags,
                               m_buffer_mem, &tag);
    if (rc == 0) {
        e->m_tag = tag;
        return 0;
    }
    UX_ERROR(STORAGE_DEVICE, 629, "pmi_storage_write result = %d\n", rc);
    end_turn(e);
    return 9;
}

int storage_device::start_read(u64 region, u64 start, u64 end, u64 flags)
{
    storage_event *e = first_waiter();
    u64 bs = m_block_size;
    u64 tag = 0;
    u64 lba = (start & -bs) / bs;
    int rc = pmi_storage_read(m_dev_id, region, lba, ((end + bs - 1) & -bs) / bs - lba, flags,
                              m_buffer_mem, &tag);
    if (rc == 0) {
        e->m_tag = tag;
        return 0;
    }
    UX_ERROR(STORAGE_DEVICE, 576, "pmi_storage_read result = %d\n", rc);
    end_turn(e);
    return 9;
}

class storage_device_a : public storage_device {
public:
    storage_device_a(u64 bus_type, u64 type, u64 port, u64 unit) __attribute__((used));
    virtual ~storage_device_a() { }
    virtual u64 get_kind();
};

class storage_device_b : public storage_device {
public:
    storage_device_b(u64 bus_type, u64 type, u64 port, u64 unit) __attribute__((used));
    virtual ~storage_device_b() { }
    virtual u64 get_kind();
};

class storage_device_c : public storage_device {
public:
    storage_device_c(u64 bus_type, u64 type, u64 port, u64 unit) __attribute__((used));
    virtual ~storage_device_c() { }
    virtual u64 get_kind();
};

u64 storage_device_a::get_kind()
{
    return 0x40000;
}

u64 storage_device_b::get_kind()
{
    return 0x20000;
}

u64 storage_device_c::get_kind()
{
    return 0x10000;
}

storage_device_a::storage_device_a(u64 bus_type, u64 type, u64 port, u64 unit)
    : storage_device(bus_type, type, port, unit)
{
    u64 muid = 0;
    kernel_allocate_partition_memory(1, m_unit, (int)(63 - cntlzd_long(m_unit)),
                                     0, 0, &m_buffer_mem, &muid);
}

storage_device_b::storage_device_b(u64 bus_type, u64 type, u64 port, u64 unit)
    : storage_device(bus_type, type, port, unit)
{
    u64 muid = 0;
    kernel_allocate_partition_memory(1, m_unit, (int)(63 - cntlzd_long(m_unit)),
                                     0, 0, &m_buffer_mem, &muid);
}

static u64 s_shared_mem;
static u64 s_shared_next;

storage_device_c::storage_device_c(u64 bus_type, u64 type, u64 port, u64 unit)
    : storage_device(bus_type, type, port, unit)
{
    if (s_shared_mem == 0) {
        u64 muid = 0;
        kernel_allocate_partition_memory(1, 0x10000, (int)(63 - cntlzd_long(0x10000)),
                                         0, 0, &s_shared_mem, &muid);
        s_shared_next = s_shared_mem;
    }
    m_buffer_mem = s_shared_next;
    s_shared_next += unit;
}
