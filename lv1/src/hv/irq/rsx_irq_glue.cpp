#define LINEAR_TABLE_FIND
#include "hvcall.h"
#include "ref.h"
#define RSX_IRQ_GLUE_UNIT
#include "io_irq.h"
#include "lpar.h"
#include "loader_param.h"

class rsx_device {
public:
    u64 region_size();
    u64 page_size();
    u64 op_205c48(u64 id);
    u64 op_205c78(u64 id);
    int irq();
    u64 op_205d2c(u64 id);
    u64 channel_user_address(u64 id);
    u64 channel_ramin_address(u64 id);
    u32 read(u32 reg);
    void write(u32 reg, u32 v);
    u64 op_206150(u64 id);
    void op_206278(u64 id, int flag);
    void op_206598(u64 id, int flag);
    void op_2068b8(u64 id, int flag);
    void op_206fdc(u64 id, int flag);
    void op_2072fc(u64 id, int flag);
    void op_207a08(u64 id, int flag);
};
extern rsx_device *g_rsx_device;

extern bool g_rsx_global_outlet_taken;

void console_port0_receive();

static inline auto_release_object *no_glue_object() { return 0; }
auto_release_object *g_rsx_glue_object = no_glue_object();

auto_release_object *rsx_glue_object(u64 id)
{
    if (id != 0)
        return 0;
    return g_rsx_glue_object;
}

class irq_function : public irq_callback {
public:
    void (*m_fn)(void *source, bool *unmask);

    irq_function(void (*fn)(void *, bool *)) : m_fn(fn) { }
    virtual ~irq_function();
    void invoke(void *source, bool *unmask) { m_fn(source, unmask); }
};

template <class T> class counted_ref {
public:
    T *m_ptr;

    counted_ref() : m_ptr(0) { }
    counted_ref(T *p) : m_ptr(0)
    {
        if (p != 0)
            p->add_ref();
        m_ptr = p;
    }
    counted_ref(const counted_ref &r) : m_ptr(0)
    {
        T *p = r.m_ptr;
        if (p != 0)
            p->add_ref();
        m_ptr = p;
    }
    ~counted_ref()
    {
        if (m_ptr != 0)
            m_ptr->release();
    }
    counted_ref &operator=(T *p)
    {
        if (p != 0)
            p->add_ref();
        T *old = m_ptr;
        m_ptr = p;
        if (old != 0)
            old->release();
        return *this;
    }

    T *operator->() const { return m_ptr; }
    T *get() const { return m_ptr; }
};

class typed_object : public auto_release_object {
public:
    const char *m_class;

    typed_object(const char *c) : m_class(c) { }
    virtual ~typed_object();
};

struct channel_outlet : weak_ref {
    channel_outlet() { owner = 0; }
    ~channel_outlet()
    {
        if (owner != 0)
            owner->detach(this);
    }

    void clear()
    {
        if (__builtin_expect(owner != 0, 1))
            owner->detach(this);
    }
    void set(auto_release_object *o)
    {
        clear();
        o->attach(this);
    }
    io_irq_outlet *live()
    {
        auto_release_object *o = owner;
        bool has = o != 0;
        if (__builtin_expect(has, 1) && __builtin_expect(o->m_count >> 2 != 0, 1))
            return (io_irq_outlet *)o;
        return 0;
    }
    bool alive()
    {
        auto_release_object *o = owner;
        int has = __builtin_expect(o != 0, 1);
        return has && __builtin_expect(o->m_count >> 2 != 0, 1);
    }
    static bool is_valid(io_irq_outlet *o)
    {
        spin_lock::lock g(&o->m_lock);
        return o->m_valid;
    }
};

extern char g_rsx_client_class[];

class rsx_client : public typed_object {
public:
    u64 m_lpar;
    u64 m_id;
    channel_outlet m_outlet0;
    channel_outlet m_outlet1;
    channel_outlet m_global;

    rsx_client(u64 id) : typed_object(g_rsx_client_class), m_lpar(0), m_id(id) { }
    virtual ~rsx_client() { }

    u64 user_address() { return g_rsx_device->channel_user_address(m_id); }
    u64 ramin_address() { return g_rsx_device->channel_ramin_address(m_id); }
    u64 op_205c48() { return g_rsx_device->op_205c48(m_id); }
    u64 op_205c78() { return g_rsx_device->op_205c78(m_id); }
    u64 op_206150() { return g_rsx_device->op_206150(m_id); }
    u64 op_205d2c() { return g_rsx_device->op_205d2c(m_id); }

    void eoi_206fdc(void *source, bool *unmask);
    void eoi_2068b8(void *source, bool *unmask);
    void eoi_206278(void *source, bool *unmask);

    void disconnect();
};

irq_function::~irq_function()
{
}

u64 rsx_client_user_address(rsx_client *c) { return c->user_address(); }
u64 rsx_client_ramin_address(rsx_client *c) { return c->ramin_address(); }

void rsx_client::eoi_206fdc(void *, bool *)
{
    g_rsx_device->op_206fdc(m_id, 1);
}

void rsx_client::eoi_2068b8(void *, bool *)
{
    g_rsx_device->op_2068b8(m_id, 1);
}

void rsx_glue_partition_event(lpar *p, int event);

void register_rsx_glue_partition_callback()
{
    new (sizeof(partition_function))
        partition_callback_node(&g_partition_callbacks, (partition_function *)0,
                                rsx_glue_partition_event);
}

void lv1_hvcall_182(hvcall_frame *f);
void lv1_hvcall_183(hvcall_frame *f);
static hvcall_entry s_hvcalls[] = {
    { 182, lv1_hvcall_182 },
    { 183, lv1_hvcall_183 },
};

void register_rsx_glue_hvcalls()
{
    register_hvcalls(2, s_hvcalls);
}

typedef void (*irq_handler_fn)(void *source, bool *unmask);
typedef callback_node<irq_function> irq_function_node;

long add_irq_handler(io_irq_table *t, int irq, const irq_handler_fn &fn)
{
    spin_lock::lock g(&t->m_lock);
    if (t->outlet(irq) != 0 || t->m_handlers[irq].m_ptr != 0)
        return 0xFE8FFD01UL;
    irq_handler_list *l = new (std::nothrow) irq_handler_list;
    if (l == 0)
        return 1;
    t->m_reserved[irq] = (u64) new (sizeof(irq_function))
        irq_function_node(&l->m_lists[0], (irq_function *)0, fn);
    l->add_ref();
    irq_handler_list *old = t->m_handlers[irq].m_ptr;
    t->m_handlers[irq].m_ptr = l;
    if (old != 0)
        old->release();
    return 0;
}

template <class T> class irq_method : public irq_callback {
public:
    counted_ref<T> m_obj;
    void (T::*m_fn)(void *source, bool *unmask);

    irq_method(counted_ref<T> obj, void (T::*fn)(void *, bool *)) : m_obj(obj), m_fn(fn) { }
    virtual ~irq_method() { }
    void invoke(void *source, bool *unmask) { (m_obj.get()->*m_fn)(source, unmask); }
};

u64 rsx_client_op_205c48(rsx_client *c) { return c->op_205c48(); }
u64 rsx_client_op_205c78(rsx_client *c) { return c->op_205c78(); }
u64 rsx_client_op_206150(rsx_client *c) { return c->op_206150(); }
u64 rsx_client_op_205d2c(rsx_client *c) { return c->op_205d2c(); }
u64 rsx_client_page_size(rsx_client *) { return g_rsx_device->page_size(); }
u64 rsx_client_region_size(rsx_client *) { return g_rsx_device->region_size(); }

void rsx_client::eoi_206278(void *, bool *)
{
    g_rsx_device->op_206278(31, 1);
}

void lv1_hvcall_182(hvcall_frame *f)
{
    f->out[0] = (u32)-20;
}

void lv1_hvcall_183(hvcall_frame *f)
{
    f->out[0] = (u32)-20;
}

class slot_table {
public:
    spin_lock m_lock;
    u64 m_owner;
    counted_ref<rsx_client> m_slots[8];
    int m_irq;

    slot_table(u64 owner);
    counted_ref<rsx_client> get(u64 i);
    void init();
    void handle_channel(u64 i, u32 status);
    int handle_irq();
    u64 release(u64 i);
    u64 assign(u64 lpar, u64 i);
    u64 connect_0(counted_ref<rsx_client> c, u64 lpar, u64 outlet);
    u64 connect_1(counted_ref<rsx_client> c, u64 lpar, u64 outlet);
    u64 open(u64 i, u64 outlet0, u64 outlet1, u64 *ramin, u64 *user);
    u64 connect_global(counted_ref<rsx_client> c, u64 lpar, u64 outlet);
};

slot_table::slot_table(u64 owner) : m_owner(owner), m_irq(0)
{
    for (u64 i = 0; i < 8; i++)
        m_slots[i] = 0;
}

counted_ref<rsx_client> slot_table::get(u64 i)
{
    if (i > 7)
        return counted_ref<rsx_client>();
    return m_slots[i];
}

template <class T>
auto_release_object *hook_method(lf_list *l, counted_ref<T> obj,
                     void (T::*fn)(void *, bool *))
{
    return new (sizeof(irq_method<T>)) irq_callback_node(l, (irq_method<T> *)0, obj, fn);
}

void rsx_glue_irq(void *source, bool *unmask);

void slot_table::init()
{
    rsx_device *d = g_rsx_device;
    if (d == 0 || m_owner != 0)
        return;
    m_irq = d->irq();
    if (m_owner == 0)
        g_rsx_glue_object = (auto_release_object *)this;
    d->op_206278(31, 1);
    for (int i = 0; i < 8; i++)
        m_slots[i] = new (std::nothrow) rsx_client(i);
    irq_handler_fn fn = rsx_glue_irq;
    add_irq_handler(g_io_irq_table, m_irq, fn);
    g_io_irq_table->route(m_irq, 0);
}

void slot_table::handle_channel(u64 i, u32 status)
{
    counted_ref<rsx_client> c;
    if (i <= 7)
        c = m_slots[i].get();
    u32 bit = 1 << i;
    if ((bit & g_rsx_device->read(396)) != 0 && (bit & g_rsx_device->read(400)) != 0 && c.get() != 0) {
        g_rsx_device->op_207a08(c->m_id, 1);
        io_irq_outlet *o = c->m_outlet0.live();
        if (o != 0 && channel_outlet::is_valid(o))
            io_irq_outlet_raise(o);
    }
    if ((bit & g_rsx_device->read(404)) != 0 && (bit & g_rsx_device->read(408)) != 0 && c.get() != 0) {
        g_rsx_device->op_2072fc(c->m_id, 1);
        io_irq_outlet *o = c->m_outlet1.live();
        if (o != 0 && channel_outlet::is_valid(o))
            io_irq_outlet_raise(o);
    }
    if ((status & 0x10000) != 0 && (int)g_rsx_device->read(388) < 0 && c.get() != 0) {
        g_rsx_device->op_206598(31, 1);
        io_irq_outlet *o = c->m_global.live();
        if (o != 0 && channel_outlet::is_valid(o)) {
            g_rsx_device->write(388, 0x80000000);
            io_irq_outlet_raise(o);
        }
    }
}

int slot_table::handle_irq()
{
    u32 status = g_rsx_device->read(384);
    unsigned short pending = status;
    if (pending & 1) {
        if ((g_rsx_device->read(404) & 1) != 0 && (g_rsx_device->read(408) & 1) != 0) {
            g_rsx_device->op_2072fc(0, 1);
            console_port0_receive();
        }
        if ((g_rsx_device->read(396) & 1) != 0 && (g_rsx_device->read(400) & 1) != 0)
            g_rsx_device->op_207a08(0, 1);
    }
    if (!g_rsx_global_outlet_taken && (status & 0x10000) != 0 && (int)g_rsx_device->read(388) < 0) {
        status &= ~0x10000;
        g_rsx_device->write(388, 0x80000000);
    }
    for (int i = 1; i != 8; i++)
        if (((pending >> i) & 1) != 0 || (status & 0x10000) != 0)
            handle_channel(i, status);
    return 1;
}

void rsx_glue_irq(void *, bool *unmask)
{
    slot_table *t = (slot_table *)g_rsx_glue_object;
    if (t != 0) {
        t->handle_irq();
        *unmask = true;
    }
}

u64 slot_table::release(u64 i)
{
    if (i > 7)
        return LV1_STATUS(1, -6);
    spin_lock::lock g(&m_lock);
    counted_ref<rsx_client> c = m_slots[i];
    if (c.get() == 0)
        return (u32)-2;
    if (c->m_lpar == 0)
        return LV1_STATUS(1, -8);
    c->m_lpar = 0;
    channel_outlet *global = &c->m_global;
    if (global->alive()) {
        g_rsx_device->op_206598(31, 1);
        g_rsx_global_outlet_taken = false;
        global->clear();
    }
    return 0;
}

u64 slot_table::assign(u64 lpar_id, u64 i)
{
    if (i > 7)
        return LV1_STATUS(2, -6);
    lpar *p = 0;
    if (lpar_id <= g_partition_table->last_id() && !g_partition_table->is_available(lpar_id))
        p = (lpar *)g_partition_table->find(lpar_id);
    if (p == 0 || __builtin_expect((int)p->m_state < 0, 0) || __builtin_expect((int)p->m_state > 3, 0))
        return LV1_STATUS(1, -6);
    spin_lock::lock g(&m_lock);
    counted_ref<rsx_client> c = m_slots[i];
    if (c.get() == 0)
        return (u32)-2;
    if (c->m_lpar != 0 || i == 0)
        return LV1_STATUS(2, -7);
    c->m_lpar = lpar_id;
    return 0;
}

static inline io_irq_outlet *find_outlet(lpar *p, u64 id)
{
    lpar_object *po = (lpar_object *)table_get(&p->m_objects, id);
    io_irq_outlet *o = (io_irq_outlet *)po;
    if (po == 0 || po->m_class != g_io_irq_outlet_class || o->m_owner != g_io_irq_owner)
        return 0;
    if (!channel_outlet::is_valid(o))
        return 0;
    return o;
}

static inline lpar *find_lpar(u64 id)
{
    int last = g_partition_table->count - 1;
    if (id <= g_partition_table->bucket_size(last) + g_partition_table->bucket_offset(last) - 1
        && !g_partition_table->is_available(id))
        return (lpar *)g_partition_table->find(id);
    return 0;
}

u64 slot_table::connect_0(counted_ref<rsx_client> c, u64 lpar_id, u64 outlet)
{
    if (c.get() == 0 || c->m_lpar != lpar_id)
        return LV1_STATUS(1, -6);
    lpar *p = find_lpar(lpar_id);
    ref<io_irq_outlet> o(0);
    o = 0;
    if (outlet != 0) {
        o = find_outlet(p, outlet);
        if (o.get() == 0)
            return (u32)-6;
        c->m_outlet0.set(o.get());
        g_rsx_device->op_2068b8(c->m_id, 1);
        counted_ref<rsx_client> held(c);
        hook_method(&o->m_on_eoi, held, &rsx_client::eoi_2068b8);
    }
    return 0;
}

u64 slot_table::connect_1(counted_ref<rsx_client> c, u64 lpar_id, u64 outlet)
{
    if (c.get() == 0 || c->m_lpar != lpar_id)
        return LV1_STATUS(1, -6);
    lpar *p = find_lpar(lpar_id);
    ref<io_irq_outlet> o(0);
    o = 0;
    if (outlet != 0) {
        o = find_outlet(p, outlet);
        if (o.get() == 0)
            return (u32)-6;
        c->m_outlet1.set(o.get());
        g_rsx_device->op_206fdc(c->m_id, 1);
        counted_ref<rsx_client> held(c);
        hook_method(&o->m_on_eoi, held, &rsx_client::eoi_206fdc);
    }
    return 0;
}

u64 slot_table::open(u64 i, u64 outlet0, u64 outlet1, u64 *ramin, u64 *user)
{
    u64 lpar_id = t_partition->m_entry.m_id;
    spin_lock::lock g(&m_lock);
    u64 r;
    if (__builtin_expect(i > 7, 1))
        return LV1_STATUS(1, -6);
    counted_ref<rsx_client> held(m_slots[i].get());
    rsx_client *c = held.get();
    if (c == 0 || c->m_lpar != lpar_id)
        return LV1_STATUS(1, -6);
    r = connect_0(counted_ref<rsx_client>(c), lpar_id, outlet0);
    if (r != 0) {
        if (r == (u32)-6)
            r = LV1_STATUS(2, -6);
        return r;
    }
    r = connect_1(counted_ref<rsx_client>(c), lpar_id, outlet1);
    if (r != 0) {
        if (r == (u32)-6)
            r = LV1_STATUS(4, -6);
        return r;
    }
    u64 base = ioif1_address(loader_params());
    *ramin = base + g_rsx_device->channel_ramin_address(c->m_id);
    *user = base + g_rsx_device->channel_user_address(c->m_id);
    return 0;
}

u64 slot_table::connect_global(counted_ref<rsx_client> c, u64 lpar_id, u64 outlet)
{
    if (c.get() == 0 || c->m_lpar != lpar_id)
        return LV1_STATUS(1, -6);
    lpar *p = find_lpar(lpar_id);
    ref<io_irq_outlet> o(0);
    o = 0;
    if (outlet != 0) {
        o = find_outlet(p, outlet);
        if (o.get() == 0)
            return (u32)-6;
        if (g_rsx_global_outlet_taken)
            return (u32)-14;
        g_rsx_global_outlet_taken = true;
        c->m_global.set(o.get());
        counted_ref<rsx_client> held(c);
        hook_method(&o->m_on_eoi, held, &rsx_client::eoi_206278);
    }
    return 0;
}

void rsx_client::disconnect()
{
    g_rsx_device->op_207a08(m_id, 1);
    g_rsx_device->op_2072fc(m_id, 1);
    m_outlet0.clear();
    m_outlet1.clear();
    channel_outlet *global = &m_global;
    if (global->alive()) {
        g_rsx_device->op_206598(31, 1);
        g_rsx_global_outlet_taken = false;
        global->clear();
    }
}

void rsx_glue_partition_event(lpar *p, int event)
{
    if (__builtin_expect(event == 3, 0)) {
        u64 id = p->m_entry.m_id;
        slot_table *t = (slot_table *)g_rsx_glue_object;
        for (int i = 0; i < 8; i++) {
            counted_ref<rsx_client> c = t->m_slots[i];
            if (c.get() != 0 && c->m_lpar == id)
                c->disconnect();
        }
    }
}
