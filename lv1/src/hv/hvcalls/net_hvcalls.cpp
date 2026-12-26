#include "memory_segment.h"
#include "hvcall.h"
#include "section.h"
#include "event_port.h"
#include "addr_pair.h"
#include "gelic.h"
#include "lpar_privilege.h"
#include "hvcall_record.h"
#include "unit_counter.h"

#define LV1_ILLEGAL_PARAMETER_AT(n)  LV1_STATUS(1UL << (n), -17)
#define LV1_NO_ENTRY_AT(n)           LV1_STATUS(1UL << (n), -6)
#define LV1_DUPLICATE_ENTRY_U        0xFFFFFFF9UL
#define LV1_WRONG_STATE_U              0xFFFFFFF5UL
#define LV1_NO_PRIVILEGE_U           0xFFFFFFFDUL
#define LV1_CONDITION_NOT_SATISFIED_U            0xFFFFFFF0UL
#define LV1_INTERNAL_ERROR_U         0xFFFF8000UL

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

class segment_lock {
public:
    spin_lock *m_lock;
    u32 m_msr;

    static void take(spin_lock *l, u32 msr)
    {
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
    segment_lock(spin_lock *l) : m_lock(l)
    {
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        m_msr = msr;
        take(l, msr);
    }
    ~segment_lock() { release(); }
    void release()
    {
        __asm__ volatile("lwsync" ::: "memory");
        m_lock->m_word = 0;
        __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr) : "memory");
    }
    void acquire() { take(m_lock, m_msr); }
};

static const u64 LAST_BUS = 4;
static const u64 NET_BUS = 1;

u64 lv1_net_stop_tx_dma(u64 bus, u64 dev)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        if (g->m_state == 2)
            st = (u32)g_gelic_dma->stop_tx_dma(g);
        else
            st = LV1_WRONG_STATE_U;
    }
    return st;
}

u64 lv1_net_add_multicast_address(u64 bus, u64 dev, u64 addr, u64 flags)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        if (g->m_state != 2)
            st = LV1_WRONG_STATE_U;
        else if (flags > 1)
            st = LV1_ILLEGAL_PARAMETER_AT(3);
        else {
            int r = g->m_card->add_multicast(addr, flags);
            if (r == -17 || r == -7)
                st = (u32)r | 4UL << 32;
            else
                st = (u32)r;
        }
    }
    return st;
}

u64 lv1_net_start_tx_dma(u64 bus, u64 dev, u64 bus_addr, u64 flags)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        if (g->m_state != 2)
            st = LV1_WRONG_STATE_U;
        else if (flags != 0)
            st = LV1_ILLEGAL_PARAMETER_AT(3);
        else
            st = (u32)g_gelic_dma->start_tx_dma(g, bus_addr, 0);
    }
    return st;
}

u64 lv1_net_remove_multicast_address(u64 bus, u64 dev, u64 addr, u64 flags)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        if (g->m_state != 2)
            st = LV1_WRONG_STATE_U;
        else if (flags > 1)
            st = LV1_ILLEGAL_PARAMETER_AT(3);
        else {
            int r = g->m_card->remove_multicast(addr, flags);
            if (r == -17 || r == -6)
                st = (u32)r | 4UL << 32;
            else
                st = (u32)r;
        }
    }
    return st;
}

u64 lv1_net_eurus_set_buffer(u64 addr, u64 size, u64 flags)
{
    hvcall_gate gate;
    u64 st;
    if (!g_net_state->m_ready)
        st = LV1_INTERNAL_ERROR_U;
    else if (flags != 0)
        st = LV1_ILLEGAL_PARAMETER_AT(2);
    else if (!lpar_is_privileged(t_partition->m_entry.m_id))
        st = LV1_NO_PRIVILEGE_U;
    else if (!g_net_state->m_wireless)
        st = LV1_CONDITION_NOT_SATISFIED_U;
    else if ((addr & 0xfff) != 0)
        goto bad_address;
    else if (__builtin_expect(size != 4096, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(1);
    else {
        st = 0;
        if (__builtin_expect((int)g_eurus->set_buffer(addr, 4096, 0) != 0, 0)) {
        bad_address:
            st = LV1_ILLEGAL_PARAMETER_AT(0);
        }
    }
    return st;
}

u64 lv1_net_eurus_send(u64 addr, u64 size, u64 flags)
{
    hvcall_gate gate;
    u64 st;
    if (!g_net_state->m_ready)
        st = LV1_INTERNAL_ERROR_U;
    else if (flags != 0)
        st = LV1_ILLEGAL_PARAMETER_AT(2);
    else if (!lpar_is_privileged(t_partition->m_entry.m_id))
        st = LV1_NO_PRIVILEGE_U;
    else if (!g_net_state->m_wireless)
        st = LV1_CONDITION_NOT_SATISFIED_U;
    else if (size > 0x5bc)
        st = LV1_ILLEGAL_PARAMETER_AT(1);
    else
        st = (u32)g_eurus->send(addr, size, 0);
    return st;
}

u64 lv1_net_control(u64 bus, u64 dev, u64 code, u64 a, u64 b, u64 c)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        return LV1_ILLEGAL_PARAMETER_AT(0);
    if (bus != NET_BUS)
        return LV1_NO_ENTRY_AT(0);
    if (dev != 0)
        return LV1_NO_ENTRY_AT(1);
    net_manager *n = g_net_state;
    spin_lock::lock l(&n->m_lock);
    net_port *g = n->m_port;
    if (g->m_state != 2)
        st = LV1_WRONG_STATE_U;
    else {
        if (lpar_is_privileged(t_partition->m_entry.m_id)) {
            if (code - 1 > 0x8000000000000001UL)
                goto bad;
        } else if (code - 1 > 10) {
        bad:
            st = LV1_ILLEGAL_PARAMETER_AT(2);
            return st;
        }
        st = (u32)g_net_controller->control(g, code, a, b, c,
                              &t_hv_thread.out[0], &t_hv_thread.out[1]);
    }
    return st;
}

u64 lv1_net_set_interrupt_mask(u64 bus, u64 dev, u64 mask, u64 cpu)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        if (g->m_state != 2)
            st = LV1_WRONG_STATE_U;
        else if (cpu != 0)
            st = LV1_ILLEGAL_PARAMETER_AT(3);
        else {
            st = 0;
            g->m_irq_mask = mask;
        }
    }
    return st;
}

u64 lv1_net_set_interrupt_status_indicator(u64 bus, u64 dev, u64 lpar_addr, u64 unused)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        memory_segment *s;
        page_store *pg;
        if (g->m_state != 2)
            st = LV1_WRONG_STATE_U;
        else if (unused != 0)
            st = LV1_ILLEGAL_PARAMETER_AT(3);
        else if ((lpar_addr & 7) != 0
                 || (s = (memory_segment *)segments_of(t_partition)->get_containing(lpar_addr, false)) == 0
                 || s->m_class_name != g_memory_segment_kind
                 || (pg = s->m_store) == 0)
            st = LV1_ILLEGAL_PARAMETER_AT(2);
        else {
            int shift = pg->m_shift;
            u64 off = lpar_addr - s->m_key;
            u64 page = (u64)pg->m_pages.get()[off >> shift];
            if (g->m_status_indicator != (u64 *)-1)
                st = LV1_DUPLICATE_ENTRY_U;
            else {
                g->m_buffer = s;
                g->m_status_indicator = (u64 *)(page + (off & ((1UL << shift) - 1)));
                segment_lock sl(&s->m_lock);
                while (s->m_done < s->m_end) {
                    sl.release();
                    s->settle(s->m_end);
                    sl.acquire();
                }
                g->m_buffer->add_user();
                st = 0;
            }
        }
    }
    return st;
}

u64 lv1_net_stop_rx_dma(u64 bus, u64 dev)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        if (g->m_state == 2) {
            st = 0;
            g->m_card->stop_rx_dma();
        } else
            st = LV1_WRONG_STATE_U;
    }
    return st;
}

u64 lv1_net_start_rx_dma(u64 bus, u64 dev, u64 bus_addr, u64 flags)
{
    hvcall_gate gate;
    u64 st;
    if (__builtin_expect(bus > LAST_BUS, 0))
        st = LV1_ILLEGAL_PARAMETER_AT(0);
    else if (bus != NET_BUS)
        st = LV1_NO_ENTRY_AT(0);
    else if (dev != 0)
        st = LV1_NO_ENTRY_AT(1);
    else {
        net_manager *n = g_net_state;
        spin_lock::lock l(&n->m_lock);
        net_port *g = n->m_port;
        if (g->m_state != 2)
            st = LV1_WRONG_STATE_U;
        else if (flags != 0)
            st = LV1_ILLEGAL_PARAMETER_AT(3);
        else
            st = (u32)g->m_card->start_rx_dma(bus_addr);
    }
    return st;
}

HVCALL_RECORD(g_hvcall_185, 185, lv1_net_add_multicast_address);
HVCALL_RECORD(g_hvcall_186, 186, lv1_net_remove_multicast_address);
HVCALL_RECORD(g_hvcall_187, 187, lv1_net_start_tx_dma);
HVCALL_RECORD(g_hvcall_188, 188, lv1_net_stop_tx_dma);
HVCALL_RECORD(g_hvcall_189, 189, lv1_net_start_rx_dma);
HVCALL_RECORD(g_hvcall_190, 190, lv1_net_stop_rx_dma);
HVCALL_RECORD(g_hvcall_191, 191, lv1_net_set_interrupt_status_indicator);
HVCALL_RECORD(g_hvcall_193, 193, lv1_net_set_interrupt_mask);
HVCALL_RECORD(g_hvcall_194, 194, lv1_net_control);
HVCALL_RECORD(g_hvcall_195, 195, lv1_net_eurus_send);
HVCALL_RECORD(g_hvcall_196, 196, lv1_net_eurus_set_buffer);
static iosys_unit s_iosys_unit;
