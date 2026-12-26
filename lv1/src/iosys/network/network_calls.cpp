#include "net_port.h"
#include "gelic.h"
#include "lpar_privilege.h"
#include "event_port.h"
#include "loader_param.h"
#include "console.h"
#include "ppe_tracer.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

int net_get_wireless_state(u64 *out)
{
    int rc = -32768;
    if (g_net_state->m_ready) {
        rc = 0;
        *out = g_eurus->m_state;
    }
    return rc;
}

int net_wireless_start(u64 a, u64 b)
{
    if (!g_net_state->m_ready)
        return -32768;
    return g_eurus->start(a, b);
}

int net_wireless_connect(u64 id)
{
    if (!g_net_state->m_ready)
        return -32768;
    return g_eurus->connect(id);
}

int net_set_mac(u64 mac, u64 a, u64 b)
{
    if (!g_net_state->m_ready)
        return -32768;
    if (mac == 0) {
        loader_param_get(loader_params(), "spider.gbe0.macaddr.0", &mac);
        if (mac == 0) {
            g_net_state->m_ready = false;
            console_puts("iosys::network::pmi_handler Can't get MAC address.\n");
            return -24;
        }
    }
    g_net_state->m_port->m_mac = mac;
    g_net_state->m_port8->m_mac = mac | 0x20000000000UL;
    if ((a | b) == 0) {
        a = -1UL;
        b = -1UL;
    }
    g_eurus->m_mac = a;
    g_eurus->m_bssid = b;
    return 0;
}
