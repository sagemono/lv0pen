#include "heap.h"
#include "ref.h"
#include "strong_ref.h"
#include "cellos_std.h"
#include "hvcall.h"
#include "vas.h"
#include "logical_spe.h"
#include "logical_console.h"
#include "thread_memory.h"
#include "section.h"
#include "ppe_context.h"
#include "addr_pair.h"
#include "unit_static.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

typedef unsigned char u8;

class lpar_outlet_watch;
class listener_member : public partition_callback {
public:
    lpar_outlet_watch *m_obj;
    void (lpar_outlet_watch::*m_fn)(void *, int);

    listener_member(lpar_outlet_watch *obj, void (lpar_outlet_watch::*fn)(void *, int))
        : m_obj(obj), m_fn(fn) { }

    ~listener_member();
    void invoke(lpar *p, int arg);
};

void listener_member::invoke(lpar *p, int arg)
{
    (m_obj->*m_fn)(p, arg);
}

listener_member::~listener_member()
{
}

class sysmgr_channel {
public:
    bool busy();
};
extern sysmgr_channel *g_sysmgr_channel;

bool kernel_sysmgr_ready()
{
    kernel_section s;
    return !g_sysmgr_channel->busy();
}

int net_get_wireless_state(u64 out);
int net_wireless_start(u64 arg0, u64 arg1);
int net_wireless_connect(u64 id);
int net_set_mac(u64 mac, u64 arg0, u64 arg1);
u64 storage_check_async_status(u64 lpar, u64 dev, u64 tag, u64 status);
u64 storage_send_device_command(u64 lpar, u64 dev, u64 cmd, u64 cmd_addr, u64 cmd_size, u64 data_addr, u64 data_size, u64 tag);
u64 storage_write(u64 lpar, u64 dev, u64 region, u64 start, u64 count, u64 flags, u64 lpar_addr, u64 tag);
u64 storage_read(u64 lpar, u64 dev, u64 region, u64 start, u64 count, u64 flags, u64 lpar_addr, u64 tag);
u64 storage_manager_create();

int kernel_net_get_wireless_state(u64 out)
{
    kernel_section s;
    return net_get_wireless_state(out);
}

int kernel_net_wireless_start(u64 arg0, u64 arg1)
{
    kernel_section s;
    return net_wireless_start(arg0, arg1);
}

int kernel_net_wireless_connect(u64 id)
{
    kernel_section s;
    return net_wireless_connect(id);
}

int kernel_net_set_mac(u64 mac, u64 arg0, u64 arg1)
{
    kernel_section s;
    return net_set_mac(mac, arg0, arg1);
}

u64 kernel_storage_check_async_status(u64 dev, u64 tag, u64 status)
{
    kernel_section s;
    return storage_check_async_status(1, dev, tag, status);
}

u64 kernel_storage_send_device_command(u64 dev, u64 cmd, u64 cmd_addr, u64 cmd_size, u64 data_addr, u64 data_size, u64 tag)
{
    kernel_section s;
    return storage_send_device_command(1, dev, cmd, cmd_addr, cmd_size, data_addr, data_size, tag);
}

u64 kernel_storage_write(u64 dev, u64 region, u64 start, u64 count, u64 flags, u64 lpar_addr, u64 tag)
{
    kernel_section s;
    return storage_write(1, dev, region, start, count, flags, lpar_addr, tag);
}

u64 kernel_storage_read(u64 dev, u64 region, u64 start, u64 count, u64 flags, u64 lpar_addr, u64 tag)
{
    kernel_section s;
    return storage_read(1, dev, region, start, count, flags, lpar_addr, tag);
}

u64 kernel_storage_manager_create()
{
    kernel_section s;
    return storage_manager_create();
}

u64 kernel_heap_statistics(unsigned int which, u64 *a, u64 *b)
{
    kernel_section s;
    u64 st[2];
    t_heap->statistics(st);
    *a = st[0];
    *b = st[1];
    return 0;
}

u64 put_iopte(u64 bus, u64 address, u64 real, u64 ioid, u64 flags, int check);
u64 kernel_put_iopte(u64 bus, u64 address, u64 real, u64 ioid, u64 flags)
{
    kernel_section s;
    return put_iopte(bus, address, real, ioid, flags, 1);
}

u64 allocate_partition_io_segment(u64 lpar, u64 bus, u64 size, u64 shift, u64 *out);
u64 kernel_allocate_io_segment(u64 bus, u64 size, u64 shift, u64 *out)
{
    kernel_section s;
    return allocate_partition_io_segment(1, bus, size, shift, out);
}

class be_ras_manager {
public:
    void detect();
};
extern be_ras_manager *g_be_ras;

void kernel_ras_detect()
{
    kernel_section s;
    g_be_ras->detect();
}

void system_shutdown(u8 a, u8 b, u8 c, u32 reason);
void kernel_system_shutdown(u8 a, u8 b, u8 c, u32 reason)
{
    kernel_section s;
    system_shutdown(a, b, c, reason);
}

void system_power_off();
void kernel_system_power_off()
{
    kernel_section s;
    system_power_off();
}

u64 clear_spe_interrupt_status(u64 id, u64 cls, u64 bits, u64 stat);
u64 get_spe_interrupt_status(u64 id, u64 cls, u64 *out);
u64 set_spe_interrupt_mask(u64 id, u64 cls, u64 mask);
u64 get_spe_irq_outlet(u64 id, u64 cls, u64 *out);
u64 destruct_logical_spe(u64 id);
u64 set_spe_transition_notifier(u64 id, u64 mask, u64 outlet);

int kernel_clear_spe_interrupt_status(u64 id, u64 cls, u64 bits)
{
    kernel_section s;
    return clear_spe_interrupt_status(id, cls, bits, 0);
}

int kernel_get_spe_interrupt_status(u64 id, u64 cls, u64 *out)
{
    kernel_section s;
    return get_spe_interrupt_status(id, cls, out);
}

int kernel_set_spe_interrupt_mask(u64 id, u64 cls, u64 mask)
{
    kernel_section s;
    return set_spe_interrupt_mask(id, cls, mask);
}

int kernel_get_spe_irq_outlet(u64 id, u64 cls, u64 *out)
{
    kernel_section s;
    return get_spe_irq_outlet(id, cls, out);
}

int kernel_destruct_logical_spe(u64 id)
{
    kernel_section s;
    return destruct_logical_spe(id);
}

int kernel_set_spe_transition_notifier(u64 id, u64 mask, u64 outlet)
{
    kernel_section s;
    return set_spe_transition_notifier(id, mask, outlet);
}

u64 kernel_default_memory_region()
{
    kernel_section s;
    return current_vas()->m_entry.m_id;
}

u64 dbgcard_receive(u64 kind, u64 a, u64 b, u64 c);
u64 kernel_dbgcard_receive(u64 kind, u64 a, u64 b, u64 c)
{
    kernel_section s;
    return dbgcard_receive(kind, a, b, c);
}

long dbgcard_check_args(u64 a, u64 b, bool two, u64 addr, u64 size);
u64 dbgcard_get(u64 kind, u64 a, u64 b, bool two, u64 what, u64 *v);
u64 kernel_dbgcard_get(u64 kind, u64 a, u64 b, bool two, u64 what, u64 *v)
{
    kernel_section s;
    long r = dbgcard_check_args(a, b, two, 0, 0);
    if (r == 0)
        r = dbgcard_get(kind, a, b, two, what, v);
    return r;
}

u64 kernel_destroy_logical_console(u64 id)
{
    kernel_section s;
    return get_logical_console_table()->destroy(1, id);
}

long destruct_event_receive_port(u64 port);
long construct_event_receive_port(u64 *out);

long kernel_destruct_event_receive_port(u64 port)
{
    kernel_section s;
    return destruct_event_receive_port(port);
}

long kernel_construct_event_receive_port(u64 *out)
{
    kernel_section s;
    return construct_event_receive_port(out);
}

struct repository_name;
class repository {
public:
    static u64 remove_node_impl(u64 id, repository_name &n, bool lock);
    static u64 modify_node_value_impl(u64 id, u64 name, u64 value, int lock);
    static u64 create_node_impl(u64 id, u64 name, u64 value, int lock);
};
u64 lpar_repository_get(u64 lpar, u64 name, u64 value, int lock);

u64 kernel_repository_remove_node(u64 id, repository_name &n)
{
    kernel_section s;
    return repository::remove_node_impl(id, n, false);
}

u64 kernel_repository_modify_node_value(u64 id, u64 name, u64 value)
{
    kernel_section s;
    return repository::modify_node_value_impl(id, name, value, 0);
}

u64 kernel_lpar_repository_get(u64 lpar, u64 name, u64 value)
{
    kernel_section s;
    return lpar_repository_get(lpar, name, value, 0);
}

u64 kernel_repository_create_node(u64 id, u64 name, u64 value)
{
    kernel_section s;
    return repository::create_node_impl(id, name, value, 0);
}

long query_region_of(u64 lpar_id, u64 address, u64 *base, u64 *size, u64 *translated,
                     u64 *page_shift, u64 *flags);
long kernel_query_region_of(u64 lpar_id, u64 address, u64 *base, u64 *size,
                            u64 *translated, u64 *page_shift, u64 *flags)
{
    kernel_section s;
    return query_region_of(lpar_id, address, base, size, translated, page_shift, flags);
}

u64 release_partition_memory(u64 lpar, u64 address);
u64 allocate_partition_memory(u64 lpar, u64 size, u64 shift, u64 kind, u64 flags,
                              u64 *address, u64 *id);

u64 kernel_release_partition_memory(u64 lpar, u64 address)
{
    kernel_section s;
    return release_partition_memory(lpar, address);
}

u64 kernel_allocate_partition_memory(u64 lpar, u64 size, u64 shift, u64 kind, u64 flags,
                                     u64 *address, u64 *id)
{
    kernel_section s;
    return allocate_partition_memory(lpar, size, shift, kind, flags, address, id);
}

void *memalign(u64 size, u64 align);
void *kernel_memalign(u64 size, u64 align)
{
    kernel_section s;
    return memalign(size, align);
}

void *kernel_allocate_pages(int order)
{
    kernel_section s;
    return allocate_pages(t_page_pool, order);
}

void system_reboot();
void kernel_system_reboot()
{
    kernel_section s;
    system_reboot();
}

class console_stream {
public:
    void set_base(int base);
};
extern console_stream g_console;
void put_long(long value);
void console_puts(const char *s);

void dump_default_vas()
{
    vas *v = current_vas();
    u64 n = 1UL << (v->m_htab_order - 7);
    u64 *p = v->ptes();
    for (u64 i = 0; i != n; i++) {
        g_console.set_base(10);
        put_long(i);
        console_puts(", ");
        for (int j = 0; j < 8; j++) {
            if (j == 4)
                console_puts("\n      ");
            console_puts("[");
            g_console.set_base(16);
            put_long(p[0]);
            console_puts(", ");
            g_console.set_base(16);
            put_long(p[1]);
            console_puts("] ");
            p += 2;
        }
        console_puts("\n");
    }
}

void kernel_dump_default_vas()
{
    kernel_section s;
    dump_default_vas();
}

u64 bus_connect_irq(u64 lpar, u64 bus, u64 dev, u64 port, u64 irq);
u64 bus_map_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 lpar_addr, u64 dma_addr, u64 size, u64 flags);
u64 bus_free_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 dma_region);
u64 bus_allocate_device_dma_region(u64 lpar, u64 bus, u64 dev, u64 io_size, u64 io_page_size, u64 flags, u64 dma_region);
u64 bus_close_device(u64 lpar, u64 bus, u64 dev);
u64 bus_open_device(u64 lpar, u64 bus, u64 dev, u64 flags);

u64 kernel_bus_connect_irq(u64 bus, u64 dev, u64 port, u64 irq)
{
    kernel_section s;
    u64 r = -17;
    if (__builtin_expect(bus <= 4, 1))
        r = bus_connect_irq(1, bus, dev, port, irq);
    return r;
}

u64 kernel_bus_map_device_dma_region(u64 bus, u64 dev, u64 lpar_addr, u64 dma_addr, u64 size, u64 flags)
{
    kernel_section s;
    u64 r = -17;
    if (__builtin_expect(bus <= 4, 1) && __builtin_expect(dev <= 11, 1))
        r = bus_map_device_dma_region(1, bus, dev, lpar_addr, dma_addr, size, flags);
    return r;
}

u64 kernel_bus_free_device_dma_region(u64 bus, u64 dev, u64 dma_region)
{
    kernel_section s;
    u64 r = -17;
    if (__builtin_expect(bus <= 4, 1) && __builtin_expect(dev <= 11, 1))
        r = bus_free_device_dma_region(1, bus, dev, dma_region);
    return r;
}

u64 kernel_bus_allocate_device_dma_region(u64 bus, u64 dev, u64 io_size, u64 io_page_size, u64 flags, u64 dma_region)
{
    kernel_section s;
    u64 r = -17;
    if (__builtin_expect(bus <= 4, 1) && __builtin_expect(dev <= 11, 1) && __builtin_expect(flags <= 3, 1))
        r = bus_allocate_device_dma_region(1, bus, dev, io_size, io_page_size, flags, dma_region);
    return r;
}

u64 kernel_bus_close_device(u64 bus, u64 dev)
{
    kernel_section s;
    u64 r = -17;
    if (__builtin_expect(bus <= 4, 1))
        r = bus_close_device(1, bus, dev);
    return r;
}

u64 kernel_bus_open_device(u64 bus, u64 dev, u64 flags)
{
    kernel_section s;
    u64 r = -17;
    if (__builtin_expect(bus <= 4, 1))
        r = bus_open_device(1, bus, dev, flags);
    return r;
}

void lpm_release();
void lpm_init();
int lpm_memory_ok();
extern bool g_guest_os_mode_set;

u64 pmi_set_guest_os_mode(u64 mode)
{
    kernel_section s;
    bool was = g_guest_os_mode_set;
    if (was) {
        console_puts("pmi_set_guest_os_mode(): already called\n");
        return (u32)-16;
    }
    g_guest_os_mode_set = true;
    if (mode == 0) {
        if ((u8)lpm_memory_ok() == 0) {
            lpm_release();
            return 0;
        }
    } else if (mode != 1) {
        console_puts("pmi_set_guest_os_mode(): wrong gos_mode\n");
        g_guest_os_mode_set = was;
        return (u32)-18;
    }
    lpm_init();
    return 0;
}

void console_port0_poll();
int kernel_console_poll()
{
    console_port0_poll();
    return 0;
}

auto_release_object *rsx_glue_object(u64 id);
class slot_table {
public:
    strong_ref<auto_release_object> get(u64 i);
    u64 release(u64 i);
    u64 assign(u64 lpar_id, u64 i);
    u64 open(u64 i, u64 outlet0, u64 outlet1, u64 *ramin, u64 *user);
};

u64 kernel_rsx_slot_open(u64 slot, u64 outlet0, u64 outlet1, u64 ramin, u64 user)
{
    kernel_section s;
    u64 r = (u32)-6;
    auto_release_object *g = rsx_glue_object(0);
    if (g != 0)
        r = ((slot_table *)g)->open(slot, outlet0, outlet1, (u64 *)ramin, (u64 *)user);
    return r;
}

u64 kernel_rsx_slot_release(u64 slot)
{
    kernel_section s;
    u64 r = (u32)-6;
    auto_release_object *g = rsx_glue_object(0);
    if (g != 0)
        r = ((slot_table *)g)->release(slot);
    return r;
}

u64 kernel_rsx_slot_assign(u64 lpar_id, u64 slot)
{
    kernel_section s;
    u64 r = (u32)-6;
    auto_release_object *g = rsx_glue_object(0);
    if (g != 0)
        r = ((slot_table *)g)->assign(lpar_id, slot);
    return r;
}

class dbgcard_link {
public:
    int transfer_out(u64 a, u64 b, bool two, u64 offset, u64 buf, u64 size, u64 *done,
                     bool real);
    int transfer_in(u64 a, u64 b, bool two, u64 offset, u64 buf, u64 size, u64 *done,
                    bool real);
};
dbgcard_link *find_dbgcard_link(u64 kind);

u64 kernel_dbgcard_write(u64 kind, u64 a, u64 b, bool two, u64 addr, u64 buf, u64 size, u64 *done)
{
    kernel_section s;
    u64 r = dbgcard_check_args(a, b, two, addr, size);
    if (r == 0) {
        if (kind == 1)
            r = (u32)find_dbgcard_link(1)->transfer_out(a, b, two, addr, buf, size, done, true);
        else
            r = LV1_STATUS(1, -8);
    }
    return r;
}

u64 kernel_dbgcard_read(u64 kind, u64 a, u64 b, bool two, u64 addr, u64 buf, u64 size, u64 *done)
{
    kernel_section s;
    u64 r = dbgcard_check_args(a, b, two, addr, size);
    if (r == 0) {
        if (kind == 1)
            r = (u32)find_dbgcard_link(1)->transfer_in(a, b, two, addr, buf, size, done, true);
        else
            r = LV1_STATUS(1, -8);
    }
    return r;
}

u32 bus_destroy(u64 lpar, u64 bus, u64 force);
u32 bus_create(u64 lpar, u64 bus);

u64 kernel_bus_destroy(u64 bus, u64 force)
{
    kernel_section s;
    u64 r = LV1_STATUS(1, -17);
    if (__builtin_expect(bus <= 4, 1))
        r = bus_destroy(t_partition->m_entry.m_id, bus, force);
    return r;
}

u64 kernel_bus_create(u64 bus)
{
    kernel_section s;
    u64 r = LV1_STATUS(1, -17);
    if (__builtin_expect(bus <= 4, 1))
        r = bus_create(t_partition->m_entry.m_id, bus);
    return r;
}

void kernel_free_page_range(u64 start, u64 end)
{
    kernel_section s;
    free_page_range(t_page_pool, start, end);
}

void kernel_free_pages(u64 address, int order)
{
    kernel_section s;
    free_pages(t_page_pool, address, order);
}

extern char sym_5dfda0[], sym_400000[], sym_600000[];
extern char sym_400000_b[];
extern bool g_low_memory_added;

long kernel_add_low_memory()
{
    kernel_section s;
    u64 r = -16;
    if (!g_low_memory_added && sym_5dfda0 != sym_400000_b) {
        u64 start = (u64)sym_400000;
        u64 end = (u64)sym_600000;
        u64 pir;
        __asm__ volatile("mfspr %0,1023" : "=r"(pir));
        r = 0;
        stockpile *pool = cpu_page_pool((u32)pir);
        memset_stub((void *)start, 0, end - start);
        pool->add_range(start, end);
        g_low_memory_added = true;
    }
    return r;
}

class dbgcard_bridge;
dbgcard_bridge *get_dbgcard_bridge();
class rsx_client;
u64 rsx_client_op_205d2c(rsx_client *c);
u64 rsx_client_op_205c78(rsx_client *c);

int kernel_rsx_client_info(u64 *a, u64 *b)
{
    kernel_section s;
    int r = 0;
    if (get_dbgcard_bridge() != 0) {
        r = 1;
        strong_ref<auto_release_object> c = ((slot_table *)rsx_glue_object(0))->get(1);
        *a = rsx_client_op_205d2c((rsx_client *)c.get());
        *b = rsx_client_op_205c78((rsx_client *)c.get());
    }
    return r;
}

int kernel_insert_htab_entry(u64 vsid, u64 va, u64 rpn, u64 *index, u64 *hi, u64 *lo)
{
    kernel_section s;
    vas *v = current_vas();
    u64 tag = ((vsid << 12) & 0x7FF000) | ((va & ~0x7FUL) << 16);
    u64 page = (va & ~0x7FUL) >> 12;
    int cls = vsid >> 61;
    int shift = 12;
    if (va & 4) {
        rpn |= ((1UL << (cls + 12)) - 1) & ~0xFFFUL;
        shift = (u8)(v->m_lp_sizes >> (8 * (7 - cls)));
    }
    u64 mask = (1UL << (v->m_htab_order - 7)) - 1;
    u64 pte[2];
    pte[1] = 0;
    pte[0] = 0;
    u64 slot = (8 * (mask & ((tag >> shift) ^ page))) & 0x7FFF8;
    u64 r = v->insert_entry(slot, va, rpn | 8, 0, 0, &slot, pte);
    if (r != 0)
        return r == 0x997997D2B58E3C03UL ? -5 : -32768;
    if (pte[0] & 2)
        *index = mask & (mask ^ (slot >> 3) ^ (pte[0] >> 12));
    else
        *index = mask & ((slot >> 3) ^ (pte[0] >> 12));
    *hi = pte[0];
    *lo = pte[1];
    return 0;
}

class lpar_outlet_watch {
public:
    lf_node *m_node;
    weak_ref m_outlet;

    lpar_outlet_watch(u64 *status, lpar *l);
    void on_partition(void *source, int event);

    static lpar_outlet_watch *of(lpar *l)
    {
        u64 a, b;
        ADDR_PAIR(a, b, sym_600f00, sym_600540);
        return (lpar_outlet_watch *)((u64)l->m_data + a - b);
    }
};

void lpar_outlet_watch_destruct(lpar *l)
{
    weak_ref *w = &lpar_outlet_watch::of(l)->m_outlet;
    if (w->owner != 0)
        w->owner->detach(w);
}

void lpar_outlet_watch::on_partition(void *source, int event)
{
    lpar *l = (lpar *)source;
    bool on = l->m_state == 2;
    if (!on)
        on = l->m_state == 3;
    if (on) {
        weak_ref *w = &m_outlet;
        io_irq_outlet *o = (io_irq_outlet *)w->owner;
        int has = __builtin_expect(o != 0, 1);
        if (has && __builtin_expect((o->m_count >> 2) != 0, 1)) {
            io_irq_outlet_raise(o);
            if (__builtin_expect(w->owner != 0, 1))
                w->owner->detach(w);
        }
        l->m_callbacks.remove(m_node);
    }
}

lpar_outlet_watch::lpar_outlet_watch(u64 *status, lpar *l) : m_node(0)
{
    m_outlet.owner = 0;
    m_node = lf_of(new (sizeof(listener_member))
        partition_callback_node(&l->m_callbacks, (listener_member *)0, this,
                                &lpar_outlet_watch::on_partition));
    if (m_node == 0 && *status == 0)
        *status = 1;
    on_partition(l, 0);
}

void lpar_outlet_watch_construct(u64 *status, lpar *l)
{
    lpar_outlet_watch *c = lpar_outlet_watch::of(l);
    if (c != 0)
        new (c) lpar_outlet_watch(status, l);
}

static inline io_irq_outlet *find_outlet(u64 id)
{
    lpar_object *po = find_object(id);
    io_irq_outlet *o = (io_irq_outlet *)po;
    if (po == 0 || po->m_class != g_io_irq_outlet_class || o->m_owner != g_io_irq_owner
        || o == 0)
        return 0;
    spin_lock::lock g(&o->m_lock);
    return o->m_valid ? o : 0;
}

u64 kernel_construct_lpar(u64, u64 outlet_id, u64 *id)
{
    kernel_section s;
    io_irq_outlet *o = 0;
    if (outlet_id != 0) {
        o = find_outlet(outlet_id);
        if (o == 0)
            return LV1_STATUS(2, -6);
    }
    u64 status = 0;
    lpar *l = new (std::nothrow) lpar(&status, 0);
    if (l == 0 || status != 0)
        return (u32)-2;
    weak_ref *w = &lpar_outlet_watch::of(l)->m_outlet;
    if (w->owner != 0)
        w->owner->detach(w);
    if (o != 0)
        o->attach(w);
    *id = l->m_entry.m_id;
    return 0;
}

u64 kernel_console_read(u64 id, u64 n, void *dst, u64 *done)
{
    kernel_section s;
    strong_ref<logical_console> c;
    c = get_logical_console_table()->find(1, id);
    if (c.get() == 0)
        return LV1_STATUS(1, -6);
    return (u32)c->read(n, dst, done);
}

u64 kernel_console_write(u64 id, u64 n, const void *src, u64 *done)
{
    kernel_section s;
    strong_ref<logical_console> c;
    c = get_logical_console_table()->find(1, id);
    if (c.get() == 0)
        return LV1_STATUS(1, -6);
    int r = c->write(n, src, done);
    if (r == 0)
        c->transmit_all();
    return (u32)r;
}

extern char g_logical_spe_class[];

static inline logical_spe *find_spe(u64 id)
{
    lpar_object *o = find_object(id);
    logical_spe *s = o != 0 && o->m_class == g_logical_spe_class ? (logical_spe *)(void *)o : 0;
    if (__builtin_expect(s == 0, 0))
        return 0;
    return s;
}

int kernel_spe_write_priv2(u64 id, u64 reg, u64 value)
{
    kernel_section s;
    logical_spe *spe = find_spe(id);
    if (spe == 0)
        return -6;
    return spe->call_locked(&logical_spe::write_priv2, reg, value, 0);
}

int kernel_spe_read_priv2(u64 id, u64 reg, u64 *value)
{
    kernel_section s;
    logical_spe *spe = find_spe(id);
    if (spe == 0)
        return -6;
    return spe->call_locked(&logical_spe::read_priv2, reg, (u64)value, 0);
}

int kernel_spe_write_ls(u64 id, u64 off, u32 value)
{
    kernel_section s;
    logical_spe *spe = find_spe(id);
    if (spe == 0)
        return -6;
    u32 v = value;
    return spe->call_locked(&logical_spe::write_problem_state, off, (u64)&v, 0);
}

int kernel_spe_read_ls(u64 id, u64 off, u64 *value)
{
    kernel_section s;
    logical_spe *spe = find_spe(id);
    bool none = spe == 0;
    bool missing = none;
    if (missing)
        return -6;
    return spe->call_locked(&logical_spe::read_problem_state, off, (u64)value, 0);
}

int kernel_spe_shadow_word(u64 id, u64, u64 *out)
{
    kernel_section s;
    logical_spe *spe = find_spe(id);
    if (spe == 0)
        return -6;
    *out = *(u64 *)(spe->m_shadow->m_page + 0x620);
    return 0;
}

void set_thread_mode_kernel(u64 mode);

static inline lpar *find_lpar(u64 id)
{
    if (id <= g_partition_table->last_id() && !g_partition_table->is_available(id))
        return (lpar *)g_partition_table->at(id);
    return 0;
}
static inline bool lpar_state_valid(lpar *l)
{
    int st = l->m_state;
    bool valid = false;
    if (__builtin_expect(st >= 0, 1))
        valid = st <= 3;
    return valid;
}

u64 kernel_start_lpar(u64 id, void *arg)
{
    kernel_section s;
    lpar *l = find_lpar(id);
    if (__builtin_expect(l == 0, 0) || __builtin_expect(!lpar_state_valid(l), 0))
        return LV1_STATUS(1, -6);
    if (l->m_system)
        return LV1_STATUS(1, -17);
    long r = l->start(arg);
    if (r == 5)
        return LV1_STATUS(1, -11);
    if (r == 7)
        return LV1_STATUS(1, -6);
    return 0;
}

u64 kernel_lpar_translate(u64 id, u64 address, u64 *real)
{
    kernel_section s;
    lpar *l = find_lpar(id);
    if (l == 0)
        return LV1_STATUS(1, -6);
    if (address > 0x3FFFFFFFFFFFFFFFUL)
        return LV1_STATUS(2, -17);
    memory_region *r = segments_of(l)->get_containing(address, false);
    if (r == 0)
        return LV1_STATUS(2, -6);
    u64 rc;
    {
        spin_lock::lock g(&r->m_lock);
        while (r->m_done < r->m_end) {
            g.release();
            r->settle(r->m_end);
            g.acquire();
        }
        u64 t = r->real_address(l, address - r->m_key, real);
        if (t == 7 || t == 0x997997D2B58E3C01UL)
            rc = LV1_STATUS(2, -13);
        else
            rc = t != 0 ? (u32)-5 : 0;
    }
    return rc;
}

bool kernel_console_has_input(u64 id)
{
    kernel_section s;
    find_lpar(1);
    strong_ref<logical_console> c;
    c = get_logical_console_table()->find(1, id);
    bool r = false;
    if (c.get() != 0)
        r = *c->m_in->m_used != 0;
    return r;
}

u64 kernel_console_map(u64 lpar_id, u64 base, u64 *bits)
{
    kernel_section s;
    if ((base & 0xFF) != 0 || base > 0xFFFF)
        return LV1_STATUS(2, -17);
    if (find_lpar(lpar_id) == 0)
        return LV1_STATUS(1, -6);
    strong_ref<logical_console> c;
    u64 id = base;
    for (u64 w = 1; w <= 4; w++) {
        u64 mask = 1UL << 63, v = 0;
        for (; id < base + w * 64; id++) {
            c = get_logical_console_table()->find(lpar_id, id);
            if (c.get() != 0)
                v |= mask;
            mask >>= 1;
        }
        *bits++ = v;
    }
    return 0;
}

static inline bool caller_is_hypervisor()
{
    lpar *l = find_lpar(1);
    return l != 0 && (lpar *)l == t_partition;
}

u64 kernel_console_getc(u64 id, int *ch)
{
    kernel_section s;
    if (!caller_is_hypervisor())
        return (u32)-6;
    strong_ref<logical_console> c;
    c = get_logical_console_table()->find(1, id);
    if (c.get() == 0)
        return LV1_STATUS(1, -6);
    char b = 0;
    u64 done;
    int r = c->read(1, &b, &done);
    *ch = b;
    return (u32)r;
}

u64 kernel_console_putc(u64 id, long ch)
{
    kernel_section s;
    if (!caller_is_hypervisor())
        return (u32)-6;
    strong_ref<logical_console> c;
    c = get_logical_console_table()->find(1, id);
    if (c.get() == 0)
        return LV1_STATUS(1, -6);
    char b = ch;
    u64 done;
    int r = c->write(1, &b, &done);
    if (r == 0)
        c->transmit_all();
    return (u32)r;
}

u64 kernel_construct_console(u64 id, u64 port, u64 flags, u64 out_size, u64 in_size,
                             u64 out_outlet, u64 in_outlet)
{
    kernel_section s;
    if (!caller_is_hypervisor())
        return (u32)-6;
    logical_console *c;
    return get_logical_console_table()->construct(1, id, port, flags, out_size, in_size,
                                                  out_outlet, in_outlet, &c);
}

u64 kernel_lpar_state(u64 id, u64 *running, u64 *arg)
{
    kernel_section s;
    lpar *l = find_lpar(id);
    if (__builtin_expect(l == 0, 0) || __builtin_expect(!lpar_state_valid(l), 0))
        return LV1_STATUS(1, -6);
    if (l->m_state != 0) {
        *running = 1;
        *arg = *(u64 *)&l->m_start_arg;
        return 0;
    }
    *running = 0;
    *arg = *(u64 *)&l->m_start_arg;
    return 0;
}

u64 kernel_stop_lpar(u64 id)
{
    {
        kernel_section s;
        lpar *l = find_lpar(id);
        if (__builtin_expect(l == 0, 0) || __builtin_expect(!lpar_state_valid(l), 0))
            return LV1_STATUS(1, -6);
        long r = l->stop();
        if (r == 5)
            return LV1_STATUS(1, -11);
        if (r == 7)
            return LV1_STATUS(1, -6);
    }
    for (;;) {
        long t;
        {
            kernel_section s;
            t = reclaim_all();
            if (t == 0)
                break;
        }
        while ((long)section_time_base() < t)
            set_thread_mode_kernel(0);
    }
    thread_memory_for(id)->check_leaks();
    return 0;
}

static inline stockpile *lpar_page_pool(u64 id)
{
    if (id == 0)
        return cpu_page_pool(cpu_id());
    if (id == 1)
        return t_page_pool;
    lpar *l = find_lpar(id);
    if (l == 0)
        return 0;
    return thread_memory_for(l->m_entry.m_id)->page_pool(0);
}

u64 kernel_move_pages(u64 from, u64 to, int order)
{
    kernel_section s;
    stockpile *src = lpar_page_pool(from);
    stockpile *dst = lpar_page_pool(to);
    void *p = src->allocate(order);
    if (p == 0)
        return (u32)-2;
    dst->add_region((u64)p, order);
    return 0;
}
