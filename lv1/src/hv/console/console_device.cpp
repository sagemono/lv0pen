#define CONSOLE_DEVICE_IMPL
#include "console_devices.h"
#include "iosys_raw.h"
#include "cpu.h"
#include "addr_pair.h"

struct sw_timer {
    u64 deadline;
};
struct sw_timer_list {
    sw_timer_list(void *, void *partition);
    ~sw_timer_list();
};

extern char g_tls_timers[], g_tls_start[];

static inline sw_timer_list *partition_timers(void *p)
{
    u64 var, start;
    ADDR_PAIR(var, start, g_tls_timers, g_tls_start);
    return (sw_timer_list *)(var + *(u64 *)((char *)p + 40) - start);
}

static inline unsigned int this_cpu()
{
    u64 pir;
    __asm__ volatile("mfspr %0,1023" : "=r"(pir));
    return pir;
}

static inline u64 time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}

static void console_device_timer(console_device *d)
{
    d->v9();
}

u32 console_device::read_bridge(u64 off)
{
    if (m_bridge == 0)
        return 0;
    return m_bridge->read32(off);
}

void console_device::write_bridge(u64 off, u32 v)
{
    if (m_bridge != 0)
        m_bridge->write32(off, v);
}

int console_device::poll(void *buf, u64 size, u16 *len)
{
    *len = 0;
    return 0;
}

class console_client {
public:
    virtual ~console_client();
    virtual void run() = 0;
};
console_client::~console_client()
{
}

void console_device::delay(u64 usec)
{
    long end = time_usec() + usec;
    while (end > time_usec())
        ;
}

inline void console_device::arm_timer()
{
    sw_timer_list *l = partition_timers(*(void **)sub_2BF304(this_cpu()));
    timer_list_remove(l, m_timer);
    m_timer->deadline = m_deadline;
    timer_list_add(l, m_timer);
}

void console_device::v9()
{
    if (m_port != 0)
        m_port->receive();
    m_deadline = time_base() + m_interval;
    arm_timer();
}

console_device::console_device(console_port *p)
    : m_port(p), m_interval(0), m_deadline(0), m_timer(0), m_bridge(0), m_busy(false)
{
}

void timer_list_destruct(void *partition)
{
    partition_timers(partition)->~sw_timer_list();
}

void timer_list_construct(void *status, void *partition)
{
    new (partition_timers(partition)) sw_timer_list(status, partition);
}

console_device::console_device(console_port *p, u64 interval, int bridge)
    : m_port(p), m_interval(interval)
{
    m_deadline = time_base() + interval;
    m_timer = 0;
    m_busy = false;
    m_bridge = g_southbridges[bridge];
    void *t = ::operator new(40, std::nothrow);
    if (t == 0) {
        m_timer = (sw_timer *)t;
        return;
    }
    sw_timer_init(t, 0, (void (*)())console_device_timer, this);
    m_timer = (sw_timer *)t;
    if (m_interval != 0)
        arm_timer();
}

#include "unit_counter.h"
static second_unit s_second_unit;
