#include "hvcall.h"
#include "section.h"
#include "hvcall_record.h"

long destruct_event_receive_port(u64 port) __attribute__((visibility("hidden")));
long construct_event_receive_port(u64 *out) __attribute__((visibility("hidden")));
long send_event_locally(u64 port) __attribute__((visibility("hidden")));

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

long lv1_destruct_event_receive_port(u64 port)
{
    hvcall_gate gate;
    return destruct_event_receive_port(port);
}

long lv1_construct_event_receive_port()
{
    hvcall_gate gate;
    return construct_event_receive_port(t_hv_thread.out);
}

long lv1_send_event_locally(u64 port)
{
    hvcall_gate gate;
    return send_event_locally(port);
}

HVCALL_RECORD(g_hvcall_18, 18, lv1_construct_event_receive_port);
HVCALL_RECORD(g_hvcall_19, 19, lv1_destruct_event_receive_port);
HVCALL_RECORD(g_hvcall_24, 24, lv1_send_event_locally);
