#ifndef LV1_NET_PORT_H
#define LV1_NET_PORT_H

typedef unsigned long u64;
typedef unsigned int u32;

#include "spin_lock.h"

class gelic_card;
class memory_segment;

class net_port {
public:
    bool m_irq;
    u32 m_wol_arg;
    int m_state;
    u64 m_mac;
    gelic_card *m_card;
    u64 m_irq_mask;
    volatile u64 m_tx_pending;
    u64 *m_status_indicator;
    memory_segment *m_buffer;

    net_port(bool irq);
    void start();
    int close();
    int open();
};

class net_manager {
public:
    char pad0[8];
    net_port *m_port8;
    net_port *m_port;
    bool m_wireless;
    bool m_eurus_present;
    char pad1a;
    bool m_ready;
    bool m_port_present[3];
    char pad1f;
    u64 m_flags;
    spin_lock m_lock;

    void suspend(u32 flags);
    int close_port(net_port *p, u64 unused);
    int open_port(net_port *p, u64 unused);
    void shutdown();
};

extern net_manager *g_net_state;

int net_get_wireless_state(u64 *out);
int net_wireless_start(u64 a, u64 b);
int net_wireless_connect(u64 id);
int net_set_mac(u64 mac, u64 a, u64 b);

#endif
