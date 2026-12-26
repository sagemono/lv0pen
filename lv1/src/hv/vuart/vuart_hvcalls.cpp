#define LINEAR_TABLE_FIND
#include "memory_segment.h"
#include "hvcall.h"
#include "section.h"
#include "event_port.h"
#include "io_irq.h"
#include "addr_pair.h"
#include "cellos_std.h"
#include "vuart_sys.h"
#include "hvcall_record.h"
#include "unit_counter.h"

#define LV1_WRONG_STATE             (-11)
#define LV1_TYPE_MISMATCH           (-8)
#define LV1_ALIGNMENT_ERROR         (-17)

#define VUART_NOT_CONNECTED         0x9FE5F901UL
#define VUART_PEER_BUSY             0x9FE5F902UL
#define VUART_SELF_CONNECT          0x9FE5F903UL
#define VUART_NO_SUCH_PORT          0x9FE5F904UL
#define VUART_DUPLICATE             0x9FE5F905UL

#define OBJECT_GOING                0x997997D2B58E3C01UL
#define OBJECT_GONE                 0x13C267C63F444F01UL

class vuart_manager {
public:
    char pad0[8];
    spin_lock m_lock;
    char pad0c[0x98 - 0x0c];
    lpar_vuart_port *m_ports[256];

    vuart_manager(u64 &status, lpar *p);
    ~vuart_manager();
    u64 configure_irq(lpar_object **outlet, u64 bitmap, memory_segment *s);
    u64 deconfigure_irq();
    u64 create_port(u64 arg, int port, int *flag);
    u64 disconnect(int port);

    lpar_vuart_port *port(int n)
    {
        spin_lock::lock g(&m_lock);
        if (__builtin_expect(n < 0, 0) || __builtin_expect(n > 255, 0))
            return 0;
        return m_ports[n];
    }
};

class vuart_coobjects {
public:
    static vuart_manager *associated_coobject(lpar *p)
    {
        u64 a, b;
        ADDR_PAIR(a, b, sym_600660, sym_600540);
        return (vuart_manager *)((u64)p->m_data + a - b);
    }
    static void construct(u64 &status, lpar *p);
    static void destruct(lpar *p);
};

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

static inline lpar *find_partition(u64 id)
{
    lpar *p = 0;
    if (id <= g_partition_table->last_id() && !g_partition_table->is_available(id))
        p = (lpar *)g_partition_table->find(id);
    return p;
}

static inline s64 failure_status(u64 r)
{
    if (r == 7)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (r == VUART_NOT_CONNECTED)
        return LV1_STATUS(1, LV1_WRONG_STATE);
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

u64 configure_virtual_uart_irq(u64 bitmap, u64 *outlet)
{
    kernel_section s;
    vuart_manager *c = vuart_coobjects::associated_coobject(t_partition);
    lpar_object *o = 0;
    u64 r = c->configure_irq(&o, bitmap, 0);
    switch (r) {
    case 0:
        *outlet = o->m_entry.m_id;
        return 0;
    case 1:
    case OBJECT_GONE:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case OBJECT_GOING:
        return LV1_STATUS(2, LV1_NO_ENTRY);
    }
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

u64 create_virtual_uart_port(u64 lpar_id, u64 port, u64 arg)
{
    kernel_section s;
    lpar *p = find_partition(lpar_id);
    if (__builtin_expect(p == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    int flag = 0;
    u64 r = vuart_coobjects::associated_coobject(p)->create_port(arg, port, &flag);
    u64 st = 0;
    switch (r) {
    case 0:
        break;
    case 1:
    case VUART_DUPLICATE:
        st = LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
        break;
    case 4:
        st = LV1_STATUS(2, LV1_DUPLICATE_ENTRY);
        break;
    default:
        st = LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
    return st;
}

void vuart_coobjects::destruct(lpar *p)
{
    associated_coobject(p)->~vuart_manager();
}

void vuart_coobjects::construct(u64 &status, lpar *p)
{
    new (associated_coobject(p)) vuart_manager(status, p);
}

u64 lv1_configure_virtual_uart_irq(u64 bitmap)
{
    hvcall_gate gate;
    if (bitmap > 0x3FFFFFFFFFFFFFFFUL)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar *p = t_partition;
    memory_segment *s = (memory_segment *)segments_of(p)->get_containing(bitmap, false);
    if (s == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 offset = bitmap - s->m_key;
    if (s->m_class_name != g_memory_segment_kind || s->m_size - offset < 32)
        return LV1_STATUS(1, LV1_TYPE_MISMATCH);
    u64 mask = -(1UL << s->m_page_shift);
    if ((offset & mask) != ((offset + 32) & mask))
        return LV1_STATUS(1, LV1_ALIGNMENT_ERROR);
    page_store *m = s->m_store;
    if (m == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar_object *o = 0;
    u64 r = vuart_coobjects::associated_coobject(p)->configure_irq(&o, (u64)m->real(offset), s);
    switch (r) {
    case 0:
        t_hv_thread.out[0] = o->m_entry.m_id;
        return 0;
    case 1:
    case OBJECT_GONE:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case 5:
        return LV1_STATUS(0, LV1_WRONG_STATE);
    case OBJECT_GOING:
        return LV1_STATUS(1, LV1_NO_ENTRY);
    }
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

u64 lv1_write_virtual_uart(u64 port, u64 buffer, u64 size)
{
    hvcall_gate gate;
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(buffer > 0x3FFFFFFFFFFFFFFFUL, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    lpar *p = t_partition;
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(p)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    memory_segment *s = (memory_segment *)segments_of(p)->get_containing(buffer, false);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 offset = buffer - s->m_key;
    if (__builtin_expect(s->m_class_name != g_memory_segment_kind, 0)
        || __builtin_expect(s->m_size - offset < size, 0))
        return LV1_STATUS(2, LV1_TYPE_MISMATCH);
    page_store *m = s->m_store;
    if (__builtin_expect(m == 0, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (__builtin_expect(live_peer(vp) == 0, 0))
        return LV1_STATUS(1, LV1_WRONG_STATE);
    u64 page = 1UL << s->m_page_shift;
    u64 chunk;
    u64 left = size;
    u64 total = 0;
    for (;;) {
        chunk = page - (offset & (page - 1));
        u64 n = std::min(left, chunk);
        if (n == 0)
            goto out;
        u64 done = 0;
        u64 r = vp->write((void *)m->real(offset), n, &done);
        if (__builtin_expect(r != 0, 0)) {
            if (total == 0)
                return failure_status(r);
            goto out;
        }
        offset += done;
        if (__builtin_expect(done == 0, 0))
            goto out;
        total += done;
        left -= done;
    }
out:
    t_hv_thread.out[0] = total;
    return 0;
}

u64 lv1_deconfigure_virtual_uart_irq()
{
    hvcall_gate gate;
    u64 st = 0;
    if (__builtin_expect(vuart_coobjects::associated_coobject(t_partition)->deconfigure_irq() != 0, 0))
        st = LV1_STATUS(0, LV1_WRONG_STATE);
    return st;
}

static inline s64 transfer_status(u64 r)
{
    if (r == 7)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (r == VUART_NOT_CONNECTED)
        return LV1_STATUS(1, LV1_WRONG_STATE);
    if (r != 0)
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    return 0;
}

u64 write_virtual_uart(u64 port, const void *buf, u64 size, u64 *done)
{
    kernel_section s;
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(t_partition)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return transfer_status(vp->write(buf, size, done));
}

u64 read_virtual_uart(u64 port, void *buf, u64 size, u64 *done)
{
    kernel_section s;
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(t_partition)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return transfer_status(vp->read(buf, size, done));
}

u64 get_virtual_uart_param(u64 port, u64 param, u64 *value)
{
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(t_partition)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 v;
    switch (param) {
    case 0:
        v = vp->get(&vp->m_tx_trigger);
        break;
    case 1:
        v = vp->get(&vp->m_rx_trigger);
        break;
    case 2:
        v = vp->get(&vp->m_interrupt_mask);
        break;
    case 3:
        *value = vp->m_rx_buf_size;
        return 0;
    case 4:
        v = vp->get(&vp->m_rx_bytes);
        break;
    case 5: {
        vuart_port *peer = live_peer(vp);
        *value = peer != 0 ? peer->m_rx_buf_size : 0;
        return 0;
    }
    case 6: {
        vuart_port *peer = live_peer(vp);
        v = 0;
        if (peer != 0)
            v = peer->get(&peer->m_rx_bytes);
        break;
    }
    case 7: {
        spin_lock::lock g(&vp->m_lock);
        v = vp->interrupt_status();
        break;
    }
    default:
        return LV1_STATUS(2, LV1_NO_ENTRY);
    }
    *value = v;
    return 0;
}

u64 lv1_get_virtual_uart_param(u64 port, u64 param)
{
    hvcall_gate gate;
    u64 v = 0;
    u64 r = get_virtual_uart_param(port, param, &v);
    t_hv_thread.out[0] = v;
    return r;
}

u64 get_virtual_uart_param_kernel(u64 port, u64 param, u64 *value)
{
    kernel_section s;
    return get_virtual_uart_param(port, param, value);
}

u64 set_virtual_uart_param(u64 port, u64 param, u64 value)
{
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(t_partition)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (param == 1) {
        vp->set(&vp->m_rx_trigger, value);
        return 0;
    }
    if (param == 0) {
        vp->set(&vp->m_tx_trigger, value);
        return 0;
    }
    if (param != 2)
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if ((value & 7) != value)
        return LV1_STATUS(4, LV1_ALIGNMENT_ERROR);
    vp->set(&vp->m_interrupt_mask, value);
    return 0;
}

u64 lv1_set_virtual_uart_param(u64 port, u64 param, u64 value)
{
    hvcall_gate gate;
    return set_virtual_uart_param(port, param, value);
}

u64 set_virtual_uart_param_kernel(u64 port, u64 param, u64 value)
{
    kernel_section s;
    return set_virtual_uart_param(port, param, value);
}

u64 lv1_read_virtual_uart(u64 port, u64 buffer, u64 size)
{
    hvcall_gate gate;
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(buffer > 0x3FFFFFFFFFFFFFFFUL, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    lpar *p = t_partition;
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(p)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    memory_segment *s = (memory_segment *)segments_of(p)->get_containing(buffer, false);
    if (__builtin_expect(s == 0, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 offset = buffer - s->m_key;
    if (__builtin_expect(s->m_class_name != g_memory_segment_kind, 0)
        || __builtin_expect(s->m_size - offset < size, 0))
        return LV1_STATUS(2, LV1_TYPE_MISMATCH);
    page_store *m = s->m_store;
    if (__builtin_expect(m == 0, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 page = 1UL << s->m_page_shift;
    u64 chunk;
    u64 left = size;
    u64 total = 0;
    u64 r;
    for (;;) {
        chunk = page - ((page - 1) & offset);
        u64 n = std::min(left, chunk);
        u64 done = 0;
        r = vp->read((void *)m->real(offset), n, &done);
        if (__builtin_expect(r != 0, 0))
            break;
        offset += done;
        if (__builtin_expect(done == 0, 0))
            goto out;
        total += done;
        left -= done;
        if (left == 0)
            goto out;
    }
    if (total == 0)
        return failure_status(r);
out:
    t_hv_thread.out[0] = total;
    return 0;
}

static inline u64 connect_status(u64 r, u64 where)
{
    switch (r) {
    case 0:
        return 0;
    case 7:
        return LV1_STATUS(2, LV1_NO_ENTRY);
    case VUART_PEER_BUSY:
        return LV1_STATUS(2, LV1_WRONG_STATE);
    case VUART_SELF_CONNECT:
        return LV1_STATUS(where, LV1_WRONG_STATE);
    case VUART_NO_SUCH_PORT:
        return LV1_STATUS(where, LV1_NO_ENTRY);
    }
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

u64 connect_virtual_uart_to_system(u64 lpar_id, u64 port, u64 system)
{
    kernel_section s;
    lpar *p = find_partition(lpar_id);
    if (__builtin_expect(p == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (__builtin_expect(system > 4, 0))
        return LV1_STATUS(4, LV1_NO_ENTRY);
    system_vuart *sys = g_system_vuart;
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(p)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    int n = system;
    if (__builtin_expect(n < 0, 0) || __builtin_expect(n > 4, 0))
        return LV1_STATUS(4, LV1_NO_ENTRY);
    vuart_port *other = sys->m_ports[n];
    if (__builtin_expect(other == 0, 0))
        return LV1_STATUS(4, LV1_NO_ENTRY);
    return connect_status(vp->connect(other), 4);
}

u64 connect_virtual_uarts(u64 lpar_id, u64 port, u64 other_id, u64 other_port)
{
    kernel_section s;
    lpar *p = find_partition(lpar_id);
    if (__builtin_expect(p == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    lpar *q = find_partition(other_id);
    if (__builtin_expect(q == 0, 0))
        return LV1_STATUS(4, LV1_NO_ENTRY);
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    if (__builtin_expect(other_port > 255, 0))
        return LV1_STATUS(8, LV1_NO_ENTRY);
    lpar_vuart_port *vp = vuart_coobjects::associated_coobject(p)->port(port);
    if (__builtin_expect(vp == 0, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    vuart_port *other = vuart_coobjects::associated_coobject(q)->port(other_port);
    if (__builtin_expect(other == 0, 0))
        return LV1_STATUS(8, LV1_NO_ENTRY);
    return connect_status(vp->connect(other), 8);
}

u64 disconnect_virtual_uart(u64 lpar_id, u64 port)
{
    kernel_section s;
    lpar *p = find_partition(lpar_id);
    if (__builtin_expect(p == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(port > 255, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u64 st = 0;
    switch (vuart_coobjects::associated_coobject(p)->disconnect(port)) {
    case 0:
        break;
    case 3:
        st = LV1_STATUS(2, LV1_NO_ENTRY);
        break;
    default:
        st = LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
    return st;
}

HVCALL_RECORD(g_hvcall_162, 162, lv1_read_virtual_uart);
HVCALL_RECORD(g_hvcall_163, 163, lv1_write_virtual_uart);
HVCALL_RECORD(g_hvcall_164, 164, lv1_set_virtual_uart_param);
HVCALL_RECORD(g_hvcall_165, 165, lv1_get_virtual_uart_param);
HVCALL_RECORD(g_hvcall_166, 166, lv1_configure_virtual_uart_irq);
HVCALL_RECORD(g_hvcall_202, 202, lv1_deconfigure_virtual_uart_irq);
static iosys_unit s_iosys_unit;
