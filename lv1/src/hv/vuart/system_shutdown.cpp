#include "vuart_sys.h"
#include "console.h"
#include "cpu.h"

class shutdown_callback {
public:
    virtual ~shutdown_callback() { }
    virtual void invoke(u32 reason) = 0;
};
typedef callback_node<shutdown_callback> shutdown_callback_node;

lf_list g_shutdown_callbacks;

bool sysmgr_request(u8 arg)
{
    vuart_port *p = g_system_vuart->console_peer();
    struct {
        sysmgr_header h;
        u8 data[2];
    } m;
    m.h.port = 0;
    m.h.reserved2 = 0;
    m.h.reserved4 = 0;
    sysmgr_checksum(&m.h);
    m.h.service = 0x10;
    m.h.version = 1;
    m.h.reserved2 = 0;
    m.h.reserved4 = 0;
    m.h.port = 0;
    m.h.size = 0;
    m.h.capacity = 0;
    m.h.checksum = sysmgr_checksum(&m.h);
    m.h.size = 2;
    m.h.capacity = 2;
    m.data[0] = 49;
    m.data[1] = arg;
    u64 done = 0;
    if (p->write(&m, 18, &done) != 0 || done != 18)
        return false;
    u64 n;
    do {
        n = p->m_rx_bytes;
        long start = time_usec();
        while ((u64)(time_usec() - start) < 100)
            ;
    } while (n == 0);
    struct {
        sysmgr_header h;
        u8 result;
    } r;
    r.h.version = 0;
    r.h.capacity = 0;
    r.h.service = 0;
    r.h.reserved2 = 0;
    r.h.reserved4 = 0;
    r.h.size = 0;
    r.h.checksum = sysmgr_checksum(&r.h);
    if (p->read(&r, 17, &n) != 0 || n != 17 || !sysmgr_checksum_ok(&r.h))
        return false;
    return r.result == 0;
}

void system_shutdown(u8 a, u8 b, u8 c, u32 reason)
{
    u64 *prev = &g_shutdown_callbacks.m_head;
    u64 cur = *prev;
    while (cur != 0) {
        shutdown_callback_node *n = (shutdown_callback_node *)(cur & ~1UL);
        u64 next = n->m_next;
        if (next & 1) {
            next &= ~1UL;
            if (lf_list::compare_and_swap(prev, cur, next) != cur) {
                prev = &g_shutdown_callbacks.m_head;
                cur = *prev;
                continue;
            }
            n->release();
            cur = next;
            continue;
        }
        prev = &n->m_next;
        n->callback()->invoke(reason);
        cur = next;
    }
    if (!rsx_console_enabled())
        return;
    sysmgr_request(0);
    g_io_irq_table->stop();
    sysmgr_header h;
    u8 data[4];
    sysmgr_iov m;
    h.capacity = 0;
    h.service = 0;
    h.version = 0;
    h.reserved2 = 0;
    h.reserved4 = 0;
    h.size = 0;
    h.checksum = sysmgr_checksum(&h);
    m.payload = data;
    h.service = 19;
    h.version = 1;
    m.header = &h;
    m.size = 4;
    h.checksum = sysmgr_checksum(&h);
    h.capacity = 4;
    data[0] = 17;
    data[1] = a;
    data[2] = b;
    data[3] = c;
    h.size = 4;
    g_sysmgr_channel->send(&m);
    for (;;)
        (void)*(volatile u32 *)(g_sysmgr_channel->m_regs + 0x8E004);
}

void system_power_off()
{
    system_shutdown(0, 0, 0, 820);
}

void system_reboot()
{
    system_shutdown(0, 0, 1, 820);
}
