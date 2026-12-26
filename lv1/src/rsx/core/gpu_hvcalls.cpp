#include "section.h"
#include "rw_spin_lock.h"
#define RSX_DEVICE_LOOKUP rsx_device_of
#define RSX_VIDEO_GET_U64
#include "rsx_driver.h"
#include "lpar.h"
#include "driver_api.h"
#include "loader_param.h"
#include "io_irq.h"
#include "cpu.h"
#include "hvcall_record.h"
#include "unit_counter.h"
#include "be_ras.h"

#define RSX_FILE "core/device.cc"

class interrupt_guard {
public:
    u64 m_msr;

    interrupt_guard()
    {
        __asm__ volatile("mfmsr %0" : "=r"(m_msr));
        __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(0UL) : "memory");
    }
    ~interrupt_guard()
    {
        __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop"
                         : : "r"(m_msr & 0xffff) : "memory");
    }
};

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

rsx_device *g_rsx_devices[16];
rsx_regs g_rsx_regs;
u32 g_rsx_device_id = 255;
u32 g_rsx_timing;
u32 g_rsx_debug;
u32 g_rsx_debug_windows;
u32 g_rsx_misc_363ef4;
u32 g_rsx_363e48;
u32 g_rsx_363e4c;
u32 g_rsx_363e50;
rsx_regs g_rsx_ramin;
bool g_rsx_banner_pending = true;

struct rsx_iomap_window {
    u64 io_offset;
    u64 size;
    u64 flags;
};
extern u64 g_rsx_iomap_mode;
extern rsx_iomap_window g_rsx_iomap_windows[9];
extern rsx_iomap_window g_rsx_attribute_windows[2];
extern const char *const g_rsx_chip_names[];

void rsx_chip_info(u64 *p0, u64 *p1, char *p2, u64 *p3, u64 *p4, u64 *p5, u64 *p6,
                   u64 *p7, u64 *p8, u64 *p9, u64 *p10, u64 *p11, u64 *p12, u64 *p13,
                   u64 *p14, u64 *p15, u64 *p16, u64 *p17, u64 *p18);

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

static inline rsx_timer *rsx_timer_of(u64 id)
{
    rsx_device *d = rsx_device_of(id);
    return d ? &d->m_timer : 0;
}
static inline void rsx_timer_start()
{
    rsx_timer *t = rsx_timer_of(g_rsx_device_id);
    if (t)
        t->start = rsx_time_base();
}
static inline void rsx_timer_stop()
{
    rsx_timer *t = rsx_timer_of(g_rsx_device_id);
    if (t)
        t->total += rsx_time_base() - t->start;
}

static inline rsx_device *rsx_caller_device()
{
    return rsx_device_of(t_partition->m_entry.m_id);
}

static inline void rsx_spin()
{
    __asm__ volatile("mr 31,31\n\tmr 31,31\n\tmr 31,31\n\tmr 31,31" ::: "memory");
}
static inline u32 rsx_read(u64 off)
{
    rsx_eieio();
    return rsx_reg(off);
}

void fir_unit::init()
{
}

void fir_unit::detect()
{
}

void fir_unit::dump()
{
}

u32 rsx_timing()
{
    return g_rsx_timing;
}

rsx_device *rsx_device_get(u64 id)
{
    return rsx_device_of(id);
}

bool rsx_read_fuses(u32 index, u64 *lo, u64 *hi)
{
    while ((rsx_read(0xC000) & 3) == 1)
        rsx_spin();
    rsx_eieio();
    u32 gate = rsx_reg(0x1540);
    rsx_eieio();
    rsx_reg(0xC000) = ((index << 16) & 0x3FFF0000) | 1;
    while ((rsx_read(0xC000) & 3) == 1)
        rsx_spin();
    u32 w0 = rsx_read(0xC010);
    u32 w1 = rsx_read(0xC014);
    u32 w2 = rsx_read(0xC018);
    u32 w3 = rsx_read(0xC01C);
    u64 a = 0, b = 0;
    for (int i = 0; i < 32; i++) {
        a = (a << 1) | ((w0 >> i) & 1);
        b = (b << 1) | ((w2 >> i) & 1);
    }
    for (int i = 0; i < 32; i++) {
        a = (a << 1) | ((w1 >> i) & 1);
        b = (b << 1) | ((w3 >> i) & 1);
    }
    *lo = a;
    *hi = b;
    rsx_eieio();
    rsx_reg(0xC000) = 1;
    while ((rsx_read(0xC000) & 3) == 1)
        rsx_spin();
    rsx_eieio();
    rsx_reg(0x1540) = gate;
    return true;
}

rsx_device *rsx_driver_device()
{
    return rsx_get_device();
}

u64 rsx_device::unmap(u64 kind)
{
    if (kind == 1) {
        if (m_audio == 0)
            return RSX_ST_ILLEGAL;
        u64 st = m_audio->unmap();
        if (st == 0)
            m_mapped[1] = 0;
        return st;
    }
    if (kind >= 16)
        return RSX_ST_ILLEGAL;
    u64 st = unmap_partition_physical(m_id, m_mapped[kind]);
    if (st != 0)
        st = RSX_ST_NO_ENTRY;
    m_mapped[kind] = 0;
    return st;
}

u64 rsx_device::map(u64 kind, u64 *address, u64 *size)
{
    if (kind <= 15 && m_mapped[kind] != 0)
        return RSX_ST_EXISTS;
    if (kind - 9 <= 6 && (g_rsx_debug_windows == 0 || t_partition->m_restricted))
        return RSX_ST_ACCESS;
    if (kind > 15) {
        *size = 0;
        *address = 0;
        return RSX_ST_ILLEGAL;
    }
    u64 st;
    switch (kind) {
    case 0:
        if (g_rsx_debug == 0)
            st = RSX_ST_ILLEGAL;
        else if (t_partition->m_restricted)
            st = RSX_ST_ACCESS;
        else {
            *size = rsx_driver_device()->m_bus->regs_size();
            st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base(), 12,
                                        rsx_driver_device()->m_bus->regs_size(), &m_mapped[0]);
        }
        break;
    case 1:
        if (m_audio == 0)
            return RSX_ST_ILLEGAL;
        st = m_audio->map(&m_mapped[1], size);
        break;
    case 2:
        *size = 0x8000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x80100, 12,
                                    *size, &m_mapped[2]);
        break;
    case 3:
        *size = 0x1000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x1000000, 12,
                                    *size, &m_mapped[3]);
        break;
    case 4:
        if (t_partition->m_restricted)
            return RSX_ST_ILLEGAL;
        *size = 0x200000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x1800000, 12,
                                    *size, &m_mapped[4]);
        break;
    case 5:
        *size = 0x1000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x8A000, 12,
                                    *size, &m_mapped[5]);
        break;
    case 6:
        *size = 0x1000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x200000, 12,
                                    *size, &m_mapped[6]);
        break;
    case 7:
        *size = 0x10000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x600000, 12,
                                    *size, &m_mapped[7]);
        break;
    case 8: {
        u32 n = rsx_driver_device()->m_memory->region_size(12);
        u64 base = rsx_driver_device()->m_memory->region_base(12);
        *size = n;
        st = map_partition_physical(m_id, base, 12, n, &m_mapped[8]);
        break;
    }
    case 9:
        *size = 0x8000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x400000, 12,
                                    *size, &m_mapped[9]);
        break;
    case 10:
        *size = 0x1000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x100000, 12,
                                    *size, &m_mapped[10]);
        break;
    case 11:
        *size = 0x1000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0xA000, 12,
                                    *size, &m_mapped[11]);
        break;
    case 12:
        *size = 0x3000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x680000, 12,
                                    *size, &m_mapped[12]);
        break;
    case 13:
        *size = 0x1000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x90000, 12,
                                    *size, &m_mapped[13]);
        break;
    case 14:
        *size = 0x2000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x2000, 12,
                                    *size, &m_mapped[14]);
        break;
    default:
        *size = 0x1000;
        st = map_partition_physical(m_id, rsx_driver_device()->m_bus->regs_base() + 0x88000, 12,
                                    *size, &m_mapped[15]);
        break;
    }
    *address = m_mapped[kind];
    return st;
}

rsx_device::~rsx_device()
{
    m_fifo->pause();
    m_graph->disable_interrupts();
    rsx_contexts_destroy();
    if (rsx_vfb *v = m_vfb) {
        v->release();
        operator delete(v);
        m_vfb = 0;
    }
    if (rsx_audio *a = m_audio) {
        a->fini();
        operator delete(a);
        m_audio = 0;
    }
    if (m_events) {
        delete m_events;
        m_events = 0;
    }
    if (rsx_video *v = m_video) {
        v->fini();
        operator delete(v);
        m_video = 0;
    }
    if (rsx_graph *g = m_graph) {
        g->destroy_ctx();
        operator delete(g);
        m_graph = 0;
    }
    if (rsx_fifo *f = m_fifo) {
        f->fini();
        operator delete(f);
        m_fifo = 0;
    }
    if (hash_table *h = m_hash) {
        h->clear();
        operator delete(h);
        m_hash = 0;
    }
    if (m_fb) {
        delete m_fb;
        m_fb = 0;
    }
    if (m_master) {
        delete m_master;
        m_master = 0;
    }
    if (m_eic) {
        ((rsx_lock *)m_eic)->hw_acquire();
        rsx_eic_release(m_eic);
    }
    if (m_memory) {
        rsx_memory::destroy(m_id);
        m_memory = 0;
    }
    if (m_core_clock) {
        delete m_core_clock;
        m_core_clock = 0;
    }
    if (m_mem_clock) {
        delete m_mem_clock;
        m_mem_clock = 0;
    }
    if (m_bus) {
        rsx_ioif0_bus_destroy();
        m_bus = 0;
    }
    if (m_channel_ids) {
        delete m_channel_ids;
        m_channel_ids = 0;
    }
    rsx_debug_destroy();
}

rsx_device::rsx_device(u64 arg, u64 id)
{
    m_arg = arg;
    m_state = 0;
    m_id = id;
    g_rsx_devices[id] = this;
    rsx_debug_create();

    m_channel_ids = new (std::nothrow) rsx_bitmap(0, 4, 1);
    RSX_ASSERT(m_channel_ids != 0, 372);
    rsx_context **contexts = m_contexts;
    contexts[0] = 0;
    contexts[1] = 0;
    contexts[2] = 0;
    memset_stub(m_mapped, 0, sizeof(m_mapped));

    m_bus = rsx_ioif0_bus_create();
    RSX_ASSERT(m_bus != 0, 382);
    g_rsx_363e48 = 0;
    g_rsx_363e4c = 0;
    g_rsx_363e50 = ~0U;
    g_rsx_ramin.base = (char *)m_bus->v13();
    g_rsx_regs.base = (char *)m_bus->regs_base();

    m_core_clock = new (std::nothrow) rsx_clock_rsx(1, 1);
    RSX_ASSERT(m_core_clock != 0, 394);
    m_mem_clock = new (std::nothrow) rsx_clock_rsx(5, 6);
    RSX_ASSERT(m_mem_clock != 0, 397);
    m_bus->init();

    m_memory = rsx_memory_create(m_id);
    RSX_ASSERT(m_memory != 0, 407);
    m_eic = (rsx_eic *)g_rsx_lock;
    RSX_ASSERT(m_eic != 0, 411);
    g_rsx_lock->init();

    m_master = new (std::nothrow) rsx_master;
    RSX_ASSERT(m_master != 0, 416);
    m_fb = new (std::nothrow) rsx_fb;
    RSX_ASSERT(m_fb != 0, 420);
    hash_table *h = (hash_table *)operator new(sizeof(hash_table), std::nothrow);
    if (h)
        h->init();
    m_hash = h;
    RSX_ASSERT(h != 0, 424);
    rsx_fifo *f = (rsx_fifo *)operator new(sizeof(rsx_fifo), std::nothrow);
    if (f)
        f->init();
    m_fifo = f;
    RSX_ASSERT(f != 0, 428);
    rsx_graph *g = (rsx_graph *)operator new(sizeof(rsx_graph), std::nothrow);
    if (g)
        g->init();
    m_graph = g;
    RSX_ASSERT(g != 0, 432);
    rsx_video *v = (rsx_video *)operator new(sizeof(rsx_video), std::nothrow);
    if (v)
        v->init();
    m_video = v;
    RSX_ASSERT(v != 0, 436);
    m_events = new (std::nothrow) rsx_event_sink;
    RSX_ASSERT(m_events != 0, 440);
    rsx_audio *a = (rsx_audio *)operator new(sizeof(rsx_audio), std::nothrow);
    if (a)
        a->init();
    m_audio = a;
    RSX_ASSERT(a != 0, 444);
    m_vfb = new (std::nothrow) rsx_vfb;
    RSX_ASSERT(m_vfb != 0, 447);

    m_graph->enable_interrupts();
    m_graph->load_ctx_hw();
    m_fifo->resume();
    memset_stub(&m_timer, 0, sizeof(m_timer));
}

u64 rsx_close(u64 id)
{
    u64 t0 = rsx_time_base();
    loader_param_table *params = loader_params();
    u64 enable;
    loader_param_get(params, "sys.lv1.rsxenable", &enable);
    if (enable <= 1)
        return RSX_ST_NO_ENTRY;
    u64 debug = 0;
    loader_param_get(params, "sys.lv1.rsxdebug", &debug);
    if (g_rsx_device_id == 255)
        return 0;
    if (g_rsx_device_id != id)
        return RSX_ST_ILLEGAL;
    rsx_device *d = rsx_device_of(g_rsx_device_id);
    if (d == 0)
        return RSX_ST_ILLEGAL;
    delete d;
    g_rsx_devices[id] = 0;
    g_rsx_device_id = 255;
    u64 t1 = rsx_time_base();
    u64 clk = tb_clk();
    if (debug == 3) {
        console_puts("rsx t:    close ");
        g_console.set_base(10);
        put_long(10 * (t1 - t0) / clk);
        console_puts(" us\n");
    }
    return 0;
}

u64 rsx_open(u64 arg, u64 id)
{
    u64 t0 = rsx_time_base();
    loader_param_table *params = loader_params();
    u64 enable;
    loader_param_get(params, "sys.lv1.rsxenable", &enable);
    if (enable <= 1)
        return RSX_ST_NO_ENTRY;
    u64 debug = 0;
    loader_param_get(params, "sys.lv1.rsxdebug", &debug);
    if (g_rsx_device_id != 255)
        return RSX_ST_BUSY;
    g_rsx_device_id = id;
    if (id > 15 || g_rsx_devices[id] != 0)
        return RSX_ST_ILLEGAL;
    new (std::nothrow) rsx_device(arg, id);
    u64 t1 = rsx_time_base();
    u64 clk = tb_clk();
    if (debug == 3) {
        console_puts("rsx t:    open ");
        g_console.set_base(10);
        put_long(10 * (t1 - t0) / clk);
        console_puts(" us\n");
    }
    return 0;
}

static void rsx_on_partition_event(lpar *p, int event);

void rsx_init()
{
    memset_stub(g_rsx_devices, 0, sizeof(g_rsx_devices));
    new (sizeof(partition_function))
        partition_callback_node(&g_partition_callbacks, (partition_function *)0, rsx_on_partition_event);
    rsx_post();
    u64 enable = 0;
    loader_param_get(loader_params(), "sys.lv1.rsxenable", &enable);
    if (enable == 3)
        g_rsx_timing = 1;
    u64 misc = 0;
    loader_param_get(loader_params(), "sys.ac.misc2", &misc);
    u64 debug = 0;
    loader_param_get(loader_params(), "sys.lv1.rsxdebug", &debug);
    if (debug != 0)
        g_rsx_debug = 1;
    else
        g_rsx_debug = 0;
    switch (misc >> 56) {
    case 1:
    case 2:
    case 4:
        g_rsx_debug_windows = 1;
        g_rsx_misc_363ef4 = 1;
        g_rsx_iomap_mode = 0;
        break;
    default:
        g_rsx_debug_windows = 0;
        g_rsx_misc_363ef4 = 0;
        g_rsx_iomap_mode = 0;
        break;
    }
}

static void rsx_on_partition_event(lpar *p, int event)
{
    g_rsx_lock->hw_acquire();
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        u64 id = p->m_entry.m_id;
        if (event == 3)
            rsx_close(id);
    }
    g_rsx_lock->hw_release();
}

extern "C" u64 lv1_gpu_context_intr(int context_id)
{
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        rsx_timer_start();
        st = RSX_ST_ILLEGAL;
        rsx_device *d = rsx_caller_device();
        u32 slot;
        rsx_context *ctx = 0;
        if (d && d->find_context(context_id, &slot))
            ctx = d->m_contexts[slot];
        if (ctx) {
            st = 0;
            t_hv_thread.out[0] = ctx->take_interrupts();
            rsx_timer_stop();
        }
    }
    g_rsx_lock->hw_release();
    return st;
}

extern "C" u64 lv1_gpu_222()
{
    if (g_rsx_iomap_mode != 0)
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    g_rsx_lock->hw_release();
    return 0;
}

extern "C" u64 lv1_gpu_context_iomap(int context_id, u64 io_offset, u64 lpar_address,
                                     u64 size, u64 flags)
{
    u64 mode = g_rsx_iomap_mode;
    if (mode > 1)
        return 0;
    if (mode != 0) {
        rsx_iomap_window *t = g_rsx_iomap_windows;
        int i;
        for (i = 0; i < 9; i++)
            if (((t[i].io_offset ^ io_offset) | (t[i].size ^ size) | (t[i].flags ^ flags)) == 0)
                break;
        if (i == 9)
            return 0;
    }

    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        rsx_timer *t = rsx_timer_of(g_rsx_device_id);
        if (t)
            t->start = rsx_time_base();
        st = RSX_ST_ILLEGAL;
        rsx_device *p = rsx_device_of(t_partition->m_entry.m_id);
        u32 slot;
        rsx_context *c = 0;
        if (p && p->find_context(context_id, &slot))
            c = p->m_contexts[slot];
        if (c) {
            st = c->iomap(io_offset, lpar_address, size, flags);
            rsx_timer *t = rsx_timer_of(g_rsx_device_id);
            if (t)
                t->total += rsx_time_base() - t->start;
        }
    }
    g_rsx_lock->hw_release();
    return st;
}

extern "C" u64 lv1_gpu_close()
{
    if (g_rsx_iomap_mode != 0)
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_close(t_partition->m_entry.m_id);
    }
    g_rsx_lock->hw_release();
    return st;
}

static inline bool rsx_map_allowed(u64 kind)
{
    u64 mode = g_rsx_iomap_mode;
    if (mode == 0)
        return true;
    switch (kind) {
    case 1:
    case 2:
    case 5:
        break;
    case 9:
    case 11:
        if (g_rsx_debug_windows == 0)
            return false;
        break;
    default:
        return false;
    }
    if (mode > 1)
        return false;
    return true;
}

extern "C" u64 lv1_gpu_device_unmap(u64 kind)
{
    if (!rsx_map_allowed(kind))
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        rsx_timer_start();
        st = RSX_ST_ILLEGAL;
        rsx_device *d = rsx_caller_device();
        if (d) {
            st = d->unmap(kind);
            rsx_timer_stop();
        }
    }
    g_rsx_lock->hw_release();
    return st;
}

extern "C" u64 lv1_gpu_device_map(u64 kind)
{
    if (!rsx_map_allowed(kind))
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        rsx_timer_start();
        st = RSX_ST_ILLEGAL;
        rsx_device *d = rsx_caller_device();
        if (d) {
            u64 address, size;
            st = d->map(kind, &address, &size);
            t_hv_thread.out[1] = size;
            t_hv_thread.out[0] = address;
            rsx_timer_stop();
        }
    }
    g_rsx_lock->hw_release();
    return st;
}

void rsx_print_banner()
{
    rsx_device *d = rsx_get_device();
    u32 chip = d->m_bus->chip();
    RSX_ASSERT(chip <= 107, 557);
    u32 mem = rsx_get_device()->m_mem_clock->frequency();
    u32 mem_mhz = mem / 1000000;
    u32 core = rsx_get_device()->m_core_clock->frequency();
    u32 shaders = rsx_rd32(0x1540);
    u32 units = rsx_rd32(0x1540);
    u64 p0, p1, p3, p4, p5, p6, p7, p8, p9, p10, p11, p12, p13, p14, p15, p16, p17, p18;
    char name[16];
    rsx_chip_info(&p0, &p1, name, &p3, &p4, &p5, &p6, &p7, &p8, &p9, &p10, &p11,
                  &p12, &p13, &p14, &p15, &p16, &p17, &p18);
    u32 vpes = (units >> 8) & 0x1FF;
    if (chip - 100 <= 7 && mem_mhz > 799)
        mem_mhz = mem / 2000000;
    console_puts("rsx:      ");
    console_puts(g_rsx_chip_names[chip]);
    console_puts(" ");
    g_console.set_base(10);
    put_long(core / 1000000);
    console_puts("/");
    put_long(mem_mhz & 0x1FFF);
    console_puts(" vpe:");
    g_console.set_base(16);
    put_long(vpes);
    console_puts(" shd:");
    g_console.set_base(16);
    put_long(shaders & 0xFF);
    console_puts(" ");
    console_puts(" [");
    console_puts(name);
    console_puts(":");
    put_long(p0);
    console_puts(":");
    put_long(p1);
    console_puts(":");
    put_long(p3);
    console_puts(":");
    put_long(p4);
    console_puts(":");
    put_long(p5);
    console_puts(":");
    put_long(p6);
    console_puts(":");
    put_long(p7);
    console_puts(":");
    put_long(p8);
    console_puts("][");
    put_long(p9);
    console_puts(":");
    put_long(p10);
    console_puts(":");
    put_long(p11);
    console_puts(":");
    put_long(p13);
    console_puts(":");
    put_long(p12);
    console_puts(":");
    put_long(p14);
    console_puts(":");
    put_long(p15);
    console_puts("][");
    put_long(p16);
    console_puts(":");
    put_long(p17);
    console_puts(":");
    put_long(p18);
    console_puts("]");
    g_console.set_base(10);
    console_puts("\n");
}

static inline u64 rsx_230(int what)
{
    lpar *caller = t_partition;
    if (rsx_device_of(caller->m_entry.m_id) == 0)
        return RSX_ST_ILLEGAL;
    rsx_timer_start();
    if (caller->m_restricted)
        return RSX_ST_ACCESS;
    u64 o0, o1, o2, o3, junk;
    switch (what) {
    case 2:
        rsx_read_fuses(0, &o0, &junk);
        rsx_read_fuses(64, &o1, &junk);
        o3 = 0;
        o2 = 0;
        break;
    case 3: {
        o0 = rsx_get_device()->m_mem_clock->frequency() / 1000000;
        o1 = rsx_get_device()->m_core_clock->frequency() / 1000000;
        o2 = rsx_read(0x1540) & 0xFF;
        o3 = (rsx_rd32(0x1540) >> 8) & 0x1FF;
        break;
    }
    case 1:
        rsx_read_fuses(128, &o0, &junk);
        rsx_read_fuses(192, &o1, &junk);
        rsx_read_fuses(256, &o2, &junk);
        rsx_read_fuses(320, &o3, &junk);
        break;
    default:
        return RSX_ST_UNSUPPORTED;
    }
    t_hv_thread.out[0] = o0;
    t_hv_thread.out[3] = o3;
    t_hv_thread.out[1] = o1;
    t_hv_thread.out[2] = o2;
    rsx_timer_stop();
    return 0;
}

extern "C" u64 lv1_gpu_230(int what)
{
    if (g_rsx_iomap_mode != 0)
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_230(what);
    }
    g_rsx_lock->hw_release();
    return st;
}

extern "C" u64 lv1_gpu_open(u64 arg)
{
    u64 *mode = &g_rsx_iomap_mode;
    if (*mode > 1)
        return 0;
    u64 gos = 0;
    loader_param_get(loader_params(), "sys.boot.gos", &gos);
    if (gos > 3)
        return RSX_ST_ILLEGAL;
    if (gos == 3)
        *mode = 1;
    hvcall_gate g;
    u64 st;
    {
        interrupt_guard ig;
        g_rsx_lock->hw_acquire();
        {
            rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
            st = rsx_open(arg, t_partition->m_entry.m_id);
        }
        g_rsx_lock->hw_release();
    }
    if (g_rsx_banner_pending) {
        rsx_get_device();
        g_rsx_banner_pending = false;
        rsx_print_banner();
    }
    return st;
}

static inline u64 rsx_memory_allocate(u64 size, u64 a2, u64 a3, u64 a4, u64 a5)
{
    rsx_timer_start();
    if (rsx_caller_device() == 0)
        return RSX_ST_ILLEGAL;
    if (size == 0) {
        rsx_bus *b = rsx_get_device()->m_bus;
        if (b == 0)
            return RSX_ST_NOMEM;
        size = (u32)(b->vram_size() - 0x200000);
    }
    rsx_mem_region *r = rsx_get_device()->m_memory->allocate(size, a2, a3, a4, a5);
    if (r == 0)
        return RSX_ST_ILLEGAL;
    t_hv_thread.out[0] = r->m_handle;
    t_hv_thread.out[1] = r->m_lpar_address;
    rsx_timer_stop();
    return 0;
}

extern "C" u64 lv1_gpu_memory_allocate(u64 size, u64 a2, u64 a3, u64 a4, u64 a5)
{
    if (g_rsx_iomap_mode > 1)
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_memory_allocate(size, a2, a3, a4, a5);
    }
    g_rsx_lock->hw_release();
    return st;
}

static inline u64 rsx_memory_free(u32 handle)
{
    rsx_timer_start();
    if (rsx_caller_device() == 0)
        return RSX_ST_ILLEGAL;
    rsx_mem_region *r = rsx_get_device()->m_memory->find(handle);
    if (r == 0)
        return RSX_ST_ILLEGAL;
    if (rsx_mem_region_in_use(r))
        return RSX_ST_BUSY;
    rsx_memory *m = rsx_get_device()->m_memory;
    if (m == 0)
        return RSX_ST_ILLEGAL;
    u64 st = m->free(r);
    rsx_timer_stop();
    return st;
}

extern "C" u64 lv1_gpu_memory_free(u32 handle)
{
    if (g_rsx_iomap_mode > 1)
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_memory_free(handle);
    }
    g_rsx_lock->hw_release();
    return st;
}

static inline void rsx_quiesce()
{
    if (g_rsx_device_id != 255) {
        rsx_timer_start();
        rsx_get_device()->m_fifo->pause();
        rsx_get_device()->m_graph->wait_idle();
    }
}

static inline u64 rsx_context_allocate(u32 handle, u64 flags)
{
    rsx_quiesce();
    rsx_device *d = rsx_caller_device();
    if (d == 0)
        return RSX_ST_ILLEGAL;
    rsx_mem_region *r = rsx_get_device()->m_memory->find(handle);
    if (r == 0)
        return RSX_ST_ILLEGAL;
    u32 slot;
    for (slot = 0; slot < 3; slot++)
        if (d->m_contexts[slot] == 0)
            break;
    if (slot == 3)
        return (u64)-2;
    rsx_context *ctx = rsx_context_create(d->m_id, r, flags);
    d->m_contexts[slot] = ctx;
    if (ctx == 0)
        return (u64)-2;
    t_hv_thread.out[0] = ctx->id();
    t_hv_thread.out[1] = ctx->control();
    t_hv_thread.out[2] = ctx->driver_info();
    t_hv_thread.out[3] = ctx->m_instance_index;
    t_hv_thread.out[4] = ctx->m_instance_handle;
    rsx_get_device()->m_fifo->resume();
    rsx_timer_stop();
    return 0;
}

extern "C" u64 lv1_gpu_context_allocate(u32 handle, u64 flags)
{
    u64 mode = g_rsx_iomap_mode;
    if (mode != 0 && ((flags & ~0x2FUL) != 0 || mode > 1))
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_context_allocate(handle, flags);
    }
    g_rsx_lock->hw_release();
    return st;
}

u64 rsx_kernel_fifo_control(u64 a1, u64 what)
{
    kernel_section s;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        switch (what) {
        case 2:
            st = 0;
            rsx_get_device()->m_fifo->pause();
            break;
        case 3:
            st = 0;
            rsx_get_device()->m_fifo->resume();
            break;
        default:
            st = RSX_ST_UNSUPPORTED;
        }
    }
    g_rsx_lock->hw_release();
    return st;
}

static inline u64 rsx_context_free(int context_id)
{
    rsx_quiesce();
    rsx_device *d = rsx_caller_device();
    u32 slot;
    if (d == 0 || !d->find_context(context_id, &slot))
        return RSX_ST_ILLEGAL;
    rsx_context *ctx = d->m_contexts[slot];
    if (ctx == 0)
        return RSX_ST_ILLEGAL;
    u32 i;
    if (d->m_contexts[0] == ctx)
        i = 0;
    else if (d->m_contexts[1] == ctx)
        i = 1;
    else if (d->m_contexts[2] == ctx)
        i = 2;
    else
        goto out;
    rsx_context_destroy(ctx);
    d->m_contexts[i] = 0;
out:
    rsx_get_device()->m_fifo->resume();
    rsx_timer_stop();
    return 0;
}

extern "C" u64 lv1_gpu_context_free(int context_id)
{
    if (g_rsx_iomap_mode > 1)
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_context_free(context_id);
    }
    g_rsx_lock->hw_release();
    return st;
}

static inline u64 rsx_attribute(u64 attribute, u64 a2, u64 a3, u64 a4, u64 a5)
{
    u64 *mode = &g_rsx_iomap_mode;
    if (rsx_caller_device() == 0)
        return RSX_ST_ILLEGAL;
    rsx_timer_start();
    u64 st;
    switch (attribute) {
    case 1:
        st = rsx_get_device()->m_video->set_crtc(a2, a3);
        break;
    case 2:
        st = rsx_get_device()->m_video->set_hold(a2, a3);
        break;
    case 3:
        st = 0;
        rsx_get_device()->m_video->set_shared(a2 != 0);
        break;
    case 256:
        st = rsx_get_device()->m_bus->attribute(256, a2, a3, a4, a5);
        break;
    case 260:
    case 512:
    case 513:
        st = RSX_ST_UNSUPPORTED;
        break;
    case 261:
        rsx_get_device();
        st = 0;
        if (!rsx_get_device()->m_graph->is_idle())
            st = RSX_ST_BUSY;
        break;
    case 514:
        st = rsx_get_device()->m_video->get(a2, a3);
        break;
    case 515:
        st = 0;
        rsx_get_device()->m_video->clear_heads();
        break;
    case 516:
        st = 0;
        rsx_get_device()->m_video->disable_head(a2);
        break;
    case 1024:
        if (a2 > 2)
            st = RSX_ST_ILLEGAL;
        else {
            st = 0;
            rsx_eieio();
            rsx_reg(4660 + 4 * a2) = a3;
        }
        break;
    case 1025:
        if (a2 > 2)
            st = RSX_ST_ILLEGAL;
        else {
            rsx_eieio();
            st = (u64)rsx_reg(4660 + 4 * a2) << 32;
        }
        break;
    case 1026:
        rsx_eieio();
        st = 0;
        rsx_reg(4740) = a2;
        break;
    case 1027:
        rsx_eieio();
        st = (u64)rsx_reg(4740) << 32;
        break;
    case 1280:
        if (g_rsx_misc_363ef4 == 0) {
            st = RSX_ST_UNSUPPORTED;
            break;
        }
        rsx_eieio();
        st = 0;
        rsx_reg(4740) = (rsx_reg(4740) & ~0x100) | ((a2 << 8) & 0x100);
        break;
    case 1281:
        if (g_rsx_misc_363ef4 == 0) {
            st = RSX_ST_UNSUPPORTED;
            break;
        }
        rsx_eieio();
        st = 0;
        rsx_reg(512) = (rsx_reg(512) & ~0x10) | ((a2 << 4) & 0x10);
        break;
    case 1282:
        if (g_rsx_misc_363ef4 == 0) {
            st = RSX_ST_UNSUPPORTED;
            break;
        }
        st = 0;
        if (a2 == 1) {
            rsx_eieio();
            rsx_reg(49216) = (rsx_reg(49216) & ~0x30000) | ((a3 << 16) & 0x30000);
        } else if (a2 == 2) {
            rsx_eieio();
            rsx_reg(49216) = (rsx_reg(49216) & ~0xC0000) | ((a3 << 18) & 0xC0000);
        }
        break;
    case 1536:
        *mode = 2;
        return 0;
    default:
        console_puts("invalid context attrib : ");
        put_long(attribute);
        st = RSX_ST_UNSUPPORTED;
        console_puts("\n");
        break;
    }
    rsx_timer_stop();
    return st;
}

extern "C" u64 lv1_gpu_attribute(u64 attribute, u64 a2, u64 a3, u64 a4, u64 a5)
{
    u64 mode = g_rsx_iomap_mode;
    if (mode != 0 && ((attribute != 3 && attribute != 256) || mode > 1))
        return 0;
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_attribute(attribute, a2, a3, a4, a5);
    }
    g_rsx_lock->hw_release();
    return st;
}

static inline bool rsx_attribute_contextless(u32 a)
{
    switch (a) {
    case 2: case 3: case 256: case 257:
    case 262: case 263: case 264: case 265:
    case 268: case 1280: case 1281:
        return true;
    }
    return false;
}

static inline u64 rsx_context_attribute(int context_id, u32 attribute, u64 a3, u64 a4,
                                       u64 a5, u64 a6)
{
    u64 *mode = &g_rsx_iomap_mode;
    rsx_timer_start();
    rsx_device *d = rsx_caller_device();
    if (d == 0)
        return RSX_ST_ILLEGAL;
    rsx_context *ctx = 0;
    u32 slot;
    if (d->find_context(context_id, &slot))
        ctx = d->m_contexts[slot];
    if (!rsx_attribute_contextless(attribute) && ctx == 0)
        return RSX_ST_ILLEGAL;
    rsx_eieio();
    rsx_wr32(9472, rsx_rd32(9472) & ~1);
    u64 st;
    switch (attribute) {
    case 1:
        st = 0;
        ctx->setup_fifo(a3, a4, a5);
        break;
    case 2:
        st = 0;
        rsx_get_device()->m_fifo->pause();
        break;
    case 3:
        st = 0;
        rsx_get_device()->m_fifo->resume();
        break;
    case 256:
        st = 0;
        rsx_get_device()->m_video->nop(a3, a4, a5);
        break;
    case 257:
        st = rsx_get_device()->m_video->set_mode(a3, a4);
        break;
    case 258: {
        rsx_channel *ch = ctx->m_channel;
        st = 0;
        if (ch)
            st = rsx_get_device()->m_video->flip(ch->id(), a3, a4);
        break;
    }
    case 259:
        st = ctx->set_flip_owner(a3, a4);
        break;
    case 260:
        st = 0;
        ctx->set_display_buffer(a3, a4 >> 32, a4, a5 >> 32, a5);
        break;
    case 261:
        st = 0;
        ctx->release_display_buffer(a3);
        break;
    case 262:
        st = 0;
        rsx_get_device()->m_master->set_lpar(a3);
        break;
    case 264:
        st = rsx_get_device()->m_video->set_output(a3, a4, a5);
        break;
    case 265:
        st = 0;
        rsx_get_device()->m_video->set_shared(a3 != 0);
        break;
    case 266: {
        char *reports = ctx->m_info;
        if (reports && a3 <= 7) {
            st = 0;
            volatile u32 *r = (volatile u32 *)(reports + (a3 << 6) + 4288);
            *r = (*r & a4) | a5;
        } else
            st = RSX_ST_ILLEGAL;
        break;
    }
    case 267:
        st = rsx_get_device()->m_video->set_flip(ctx, a3, a4, a5, a6);
        break;
    case 268:
        st = rsx_get_device()->m_video->arm_flip(a3, a4);
        break;
    case 513:
        rsx_eieio();
        st = 0;
        rsx_wr32(0x400720, rsx_rd32(0x400720) | 1);
        break;
    case 514:
        rsx_eieio();
        st = 0;
        rsx_get_device()->m_events->post(768, rsx_reg(0x2100), 0, 0, 0, 0);
        break;
    case 768: {
        rsx_iomap_window *w = g_rsx_attribute_windows;
        if (*mode == 0
            || ((a3 ^ w[0].io_offset) | (a4 ^ w[0].size) | (a5 ^ w[0].flags)) == 0
            || ((a3 ^ w[1].io_offset) | (a4 ^ w[1].size) | (a5 ^ w[1].flags)) == 0) {
            st = ctx->set_tile(a3, a4 >> 32, a4, a5 >> 32, a5);
            if (*mode != 0 && a3 == 12)
                *mode = 2;
        } else
            st = 0;
        break;
    }
    case 769:
        st = ctx->set_zcull(a3, a4 >> 32, a4, a5 >> 32, a5, a6 >> 32, a6);
        break;
    case 770:
        st = ctx->set_zcull2(a3, a4 >> 32, a4, a5 >> 32, a5, a6 >> 32, a6, a3 >> 32);
        break;
    case 1024:
        st = rsx_set_semaphores(a3, a4, 0);
        break;
    case 1536:
        st = rsx_get_device()->m_vfb->map(ctx, a3, a4, a5);
        break;
    case 1537:
        st = rsx_get_device()->m_vfb->blit(a3, a4, a5, a6);
        break;
    case 1538:
        st = rsx_get_device()->m_vfb->wait(a3);
        break;
    case 1539:
        st = rsx_get_device()->m_vfb->detach();
        break;
    default:
        st = RSX_ST_UNSUPPORTED;
        break;
    }
    rsx_eieio();
    rsx_wr32(9472, rsx_rd32(9472) | 1);
    rsx_timer_stop();
    return st;
}

extern "C" u64 lv1_gpu_context_attribute(int context_id, u32 attribute, u64 a3, u64 a4,
                                         u64 a5, u64 a6)
{
    u64 mode = g_rsx_iomap_mode;
    if (mode != 0) {
        if (attribute == 514) {
            if (g_rsx_debug_windows == 0)
                return 0;
        } else if (attribute == 257 || attribute - 1 <= 2 || attribute == 768) {
            if (mode > 1)
                return 0;
        } else
            return 0;
    }
    hvcall_gate g;
    interrupt_guard ig;
    g_rsx_lock->hw_acquire();
    u64 st;
    {
        rw_spin_lock::writer_lock w(&g_rsx_lock->m_lock);
        st = rsx_context_attribute(context_id, attribute, a3, a4, a5, a6);
    }
    g_rsx_lock->hw_release();
    return st;
}

HVCALL_RECORD(g_hvcall_210, 210, lv1_gpu_open);
HVCALL_RECORD(g_hvcall_211, 211, lv1_gpu_close);
HVCALL_RECORD(g_hvcall_228, 228, lv1_gpu_attribute);
HVCALL_RECORD(g_hvcall_212, 212, lv1_gpu_device_map);
HVCALL_RECORD(g_hvcall_213, 213, lv1_gpu_device_unmap);
HVCALL_RECORD(g_hvcall_214, 214, lv1_gpu_memory_allocate);
HVCALL_RECORD(g_hvcall_216, 216, lv1_gpu_memory_free);
HVCALL_RECORD(g_hvcall_217, 217, lv1_gpu_context_allocate);
HVCALL_RECORD(g_hvcall_218, 218, lv1_gpu_context_free);
HVCALL_RECORD(g_hvcall_225, 225, lv1_gpu_context_attribute);
HVCALL_RECORD(g_hvcall_221, 221, lv1_gpu_context_iomap);
HVCALL_RECORD(g_hvcall_222, 222, lv1_gpu_222);
HVCALL_RECORD(g_hvcall_227, 227, lv1_gpu_context_intr);
HVCALL_RECORD(g_hvcall_230, 230, lv1_gpu_230);
static iosys_unit s_iosys_unit;
