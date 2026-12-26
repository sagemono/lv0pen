#include "hvcall.h"
#include "section.h"
#include "event_port.h"
#include "ppe_context.h"
#include "cpu.h"
#include "cellos_std.h"

#include "hvcall_record.h"

#define LV1_NO_PRIVILEGE        (-11)

static inline u64 *hv_out() { return &t_context_data.m_r1280[9]; }

long lv1_get_logical_partition_id()
{
    hvcall_gate gate;
    hv_out()[0] = t_partition->m_entry.m_id;
    return 0;
}

long lv1_shutdown_logical_partition(u64 how)
{
    hvcall_gate gate;
    u64 s = 0;
    if (t_partition->start((void *)how) == 5)
        s = LV1_STATUS(0, LV1_NO_PRIVILEGE);
    return s;
}

long lv1_panic(u64 howto)
{
    hvcall_gate gate;
    u64 s = 0;
    if (t_partition->start((void *)(howto | 2)) == 5)
        s = LV1_STATUS(0, LV1_NO_PRIVILEGE);
    return s;
}

HVCALL_RECORD(g_hvcall_74, 74, lv1_get_logical_partition_id);
HVCALL_RECORD(g_hvcall_44, 44, lv1_shutdown_logical_partition);
HVCALL_RECORD(g_hvcall_255, 255, lv1_panic);
