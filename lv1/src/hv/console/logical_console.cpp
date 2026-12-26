#define SPIN_LOCK_PLAIN_DTOR
#include "logical_console.h"
#include "loader_param.h"
#include "cpu.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

extern char g_logical_console_class[];

static logical_console_table *g_logical_consoles;

static inline io_irq_outlet *find_outlet(lpar *l, u64 id)
{
    io_irq_outlet *o = (io_irq_outlet *)table_get(&l->m_objects, id);
    if (o != 0 && o->m_class == g_io_irq_outlet_class && o->m_owner == g_io_irq_owner) {
        spin_lock::lock g(&o->m_lock);
        __asm__("" : "+m"(g));
        if (o->m_valid)
            return o;
    }
    return 0;
}

#define OUTLET_INVALID          0x96095A03UL

static inline void raise_outlet(io_irq_outlet *outlet)
{
    strong_ref<io_irq_outlet> o(outlet);
    bool valid;
    {
        spin_lock::lock g(&o->m_lock);
        __asm__("" : "+m"(g));
        valid = o->m_valid;
    }
    if (valid) {
        switch (io_irq_outlet_raise(o)) {
        case 0:
        case OUTLET_INVALID:
            break;
        default:
            abort();
        }
    }
}

u64 logical_console::pending()
{
    if (m_out == 0)
        return 0;
    return *m_out->m_used;
}

logical_console_table *get_logical_console_table()
{
    return g_logical_consoles;
}

bool logical_console_table::allow_large_id()
{
    return m_allow_large_id;
}

static void logical_console_on_partition_event(lpar *p, int event);

void register_logical_console_callback()
{
    new (sizeof(partition_function))
        partition_callback_node(&g_partition_callbacks, (partition_function *)0, logical_console_on_partition_event);
}

int logical_console::flush()
{
    if (m_port == 0)
        return -2;
    return m_port->flush();
}

int logical_console::read(u64 n, void *dst, u64 *done)
{
    u64 got = 0;
    *done = 0;
    if (m_in == 0)
        return -2;
    m_in->read(dst, n, &got);
    *done = got;
    return got != 0 ? 0 : LV1_EMPTY;
}

int logical_console::write(u64 n, const void *src, u64 *done)
{
    u64 put = 0;
    *done = 0;
    if (m_out == 0)
        return -2;
    time_sec();
    platform_mode_zero(loader_params());
    while (n != 0) {
        if (m_out->write(src, n, &put) != 0) {
            *done += put;
            return LV1_CONDITION_NOT_SATISFIED;
        }
        n -= put;
        *done += put;
        src = (const char *)src + put;
    }
    return 0;
}

logical_console::~logical_console()
{
    delete m_out;
    delete m_in;
}

__attribute__((used)) inline logical_console *console_node::find(u64 lpar, u16 id)
{
    if (m_console == 0)
        return 0;
    if (id == m_console->m_id && m_console->m_lpar_id == lpar)
        return m_console;
    return m_next->find(lpar, id);
}

int logical_console::receive()
{
    int rc = -2;
    if (m_in == 0)
        return rc;
    u64 used = *m_in->m_used;
    if (m_port != 0)
        rc = m_port->deliver(m_in, m_id, m_lpar_id);
    if (used == 0 && *m_in->m_used != 0 && m_in_outlet != 0)
        raise_outlet(m_in_outlet);
    return rc;
}

int logical_console::transmit(bool all)
{
    if (m_out == 0 || m_port == 0)
        return -2;
    int rc = 0;
    u64 used = *m_out->m_used;
    if (used != 0) {
        u64 size = *m_out->m_size;
        rc = m_port->transmit(m_out, m_id, m_lpar_id, all);
        if (used == size && *m_out->m_used != *m_out->m_size && m_out_outlet != 0)
            raise_outlet(m_out_outlet);
    }
    return rc;
}

int logical_console::transmit_all()
{
    return transmit(true);
}

logical_console *logical_console_table::lookup(u64 lpar, u16 id)
{
    strong_ref<console_node> n;
    n = m_buckets[bucket(lpar, id)]->m_next;
    return n->find(lpar, id);
}

logical_console *logical_console_table::find(u64 lpar, u16 id)
{
    rw_spin_lock::reader_lock g(&m_lock);
    return lookup(lpar, id);
}

void logical_console_table::reset()
{
    rw_spin_lock::writer_lock g(&m_lock);
    for (u64 i = 0; i < 8; i++) {
        new (&m_buckets[i]) strong_ref<console_node>();
        m_buckets[i] = new (std::nothrow) console_node();
    }
}

int logical_console_init()
{
    logical_console_table *t = new (std::nothrow) logical_console_table;
    g_logical_consoles = t;
    t->m_buckets = (strong_ref<console_node> *)std::malloc(8 * sizeof(strong_ref<console_node>));
    g_logical_consoles->reset();
    u64 v = 0;
    loader_param_get(loader_params(), "lc.allow.large_id", &v);
    if (v != 0)
        g_logical_consoles->m_allow_large_id = true;
    return 1;
}

static inline void unlink_node(const strong_ref<console_node> &n)
{
    n->m_console->m_open = false;
    n->m_next->m_prev = n->m_prev;
    n->m_prev->m_next = n->m_next;
    n->m_console = 0;
}

int console_node::remove_partition(u64 lpar)
{
    strong_ref<console_node> n;
    n = m_next;
    while (n->m_console != 0) {
        if (n->m_console->m_lpar_id == lpar)
            unlink_node(n);
        n = n->m_next;
    }
    return 0;
}

int logical_console_table::remove_partition(u64 lpar)
{
    rw_spin_lock::writer_lock g(&m_lock);
    strong_ref<console_node> n;
    for (int i = 0; i < 8; i++) {
        n = m_buckets[i];
        n->remove_partition(lpar);
    }
    return 0;
}

static void logical_console_on_partition_event(lpar *p, int event)
{
    if (__builtin_expect(event == 3, 0))
        g_logical_consoles->remove_partition(p->m_entry.m_id);
}

int console_node::remove(strong_ref<logical_console> c)
{
    strong_ref<console_node> n;
    n = m_next;
    for (;;) {
        if (n->m_console == 0)
            return 0;
        if (n->m_console->m_id == c->m_id && n->m_console->m_lpar_id == c->m_lpar_id) {
            unlink_node(n);
            return 1;
        }
        n = n->m_next;
    }
}

static inline void remove_console(logical_console_table *t, strong_ref<logical_console> c)
{
    t->m_buckets[logical_console_table::bucket(c->m_lpar_id, c->m_id)]->remove(c);
}

u64 logical_console_table::destroy(u64 lpar, u64 id)
{
    if (id > 0xFFFF)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER_VALUE);
    rw_spin_lock::writer_lock g(&m_lock);
    strong_ref<logical_console> c;
    c = lookup(lpar, id);
    if (c == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    remove_console(this, c);
    return 0;
}

int console_node::insert(strong_ref<logical_console> c)
{
    strong_ref<console_node> n;
    n = new (std::nothrow) console_node(c);
    m_next->m_prev = n;
    n->m_next = m_next;
    n->m_prev = this;
    m_next = n;
    return 1;
}

inline logical_console::logical_console(u64 lpar, u16 id, console_port *port, u64 out_size,
                                 u64 in_size, console_ring *out, console_ring *in,
                                 strong_ref<io_irq_outlet> out_outlet,
                                 strong_ref<io_irq_outlet> in_outlet)
    : typed_object(g_logical_console_class), m_lpar_id(lpar), m_id(id), m_port(port),
      m_out_size(out_size), m_in_size(in_size), m_out(out), m_in(in),
      m_out_outlet(out_outlet), m_in_outlet(in_outlet), m_open(true)
{
}

static inline void add_console(logical_console_table *t, strong_ref<logical_console> c)
{
    t->m_buckets[logical_console_table::bucket(c->m_lpar_id, c->m_id)]->insert(c);
}

u64 logical_console_table::construct(u64 lpar, u64 id, u64 port, u64 flags, u64 out_size,
                                     u64 in_size, u64 out_outlet, u64 in_outlet,
                                     logical_console **out)
{
    if (id > 0xFFFF)
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER_VALUE);
    if (flags != 0)
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER_VALUE);
    u64 mem = memory_size(loader_params());
    if (out_size >= mem)
        return LV1_STATUS(8, LV1_RESOURCE_SHORTAGE);
    if (in_size >= mem)
        return LV1_STATUS(0x10, LV1_RESOURCE_SHORTAGE);
    console_port *cp = 0;
    if (find_console_port(port, &cp) != 0)
        return LV1_STATUS(2, LV1_NO_ENTRY);

    rw_spin_lock::writer_lock g(&m_lock);
    strong_ref<logical_console> existing;
    existing = lookup(lpar, id);
    if (existing != 0)
        return LV1_STATUS(1, LV1_DUPLICATE_ENTRY);

    class lpar *l = (class lpar *)table_get(g_partition_table, lpar);
    strong_ref<io_irq_outlet> out_o;
    if (out_outlet != 0) {
        out_o = find_outlet(l, out_outlet);
        if (out_o == 0)
            return LV1_STATUS(0x20, LV1_NO_ENTRY);
    }
    strong_ref<io_irq_outlet> in_o;
    if (in_outlet != 0) {
        in_o = find_outlet(l, in_outlet);
        if (in_o == 0)
            return LV1_STATUS(0x40, LV1_NO_ENTRY);
    }

    console_ring *ob = new (std::nothrow) console_ring(out_size);
    if (ob == 0)
        return LV1_STATUS(8, LV1_RESOURCE_SHORTAGE);
    if (ob->m_data == 0) {
        delete ob;
        return LV1_STATUS(8, LV1_RESOURCE_SHORTAGE);
    }
    console_ring *ib = new (std::nothrow) console_ring(in_size);
    if (ib == 0) {
        delete ob;
        return LV1_STATUS(0x10, LV1_RESOURCE_SHORTAGE);
    }
    if (ib->m_data == 0) {
        delete ob;
        delete ib;
        return LV1_STATUS(0x10, LV1_RESOURCE_SHORTAGE);
    }

    strong_ref<logical_console> c;
    c = new (std::nothrow) logical_console(lpar, id, cp, out_size, in_size, ob, ib, out_o, in_o);
    if (c == 0) {
        delete ob;
        delete ib;
        return (u32)LV1_RESOURCE_SHORTAGE;
    }
    *out = c;
    add_console(this, c);
    return 0;
}
