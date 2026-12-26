#include "hvcall.h"
#include "section.h"
#include "event_port.h"
#include "iosys_storage.h"
#include "hvcall_record.h"

struct hv_thread_regs {
    char pad0[0x540];
    u64 ret;
    u64 out[8];
};
extern __thread hv_thread_regs t_hv_regs __asm__("t_hv_thread");

u64 lv1_storage_write(u64 dev, u64 region, u64 start, u64 count, u64 flags, u64 lpar_addr)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.out[0] = 0;
    return (u32)storage_write(p->m_entry.m_id, dev, region, start, count, flags, lpar_addr,
                              &t_hv_regs.out[0]);
}

u64 lv1_storage_read(u64 dev, u64 region, u64 start, u64 count, u64 flags, u64 lpar_addr)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.out[0] = 0;
    return (u32)storage_read(p->m_entry.m_id, dev, region, start, count, flags, lpar_addr,
                             &t_hv_regs.out[0]);
}

u64 lv1_storage_set_region_acl(u64 dev, u64 region, u64 laid, u64 rights)
{
    hvcall_gate gate;
    return (u32)storage_set_region_acl(t_partition->m_entry.m_id, dev, region, laid, rights,
                                       &t_hv_regs.out[0]);
}

u64 lv1_storage_get_region_acl(u64 dev, u64 region, u64 index)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.out[0] = 0;
    t_hv_regs.out[1] = 0;
    return (u32)storage_get_region_acl(p->m_entry.m_id, dev, region, index, &t_hv_regs.out[0],
                                       &t_hv_regs.out[1]);
}

u64 lv1_storage_delete_region(u64 dev, u64 region)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.out[0] = 0;
    return (u32)storage_delete_region(p->m_entry.m_id, dev, region, &t_hv_regs.out[0]);
}

u64 lv1_storage_create_region(u64 dev, u64 start, u64 count, u64 unknown, u64 laid)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.out[0] = 0;
    t_hv_regs.out[1] = 0;
    return (u32)storage_create_region(p->m_entry.m_id, dev, start, count, unknown, laid,
                                      &t_hv_regs.out[0], &t_hv_regs.out[1]);
}

u64 lv1_storage_check_async_status(u64 dev, u64 tag)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.ret = 0;
    return (u32)storage_check_async_status(p->m_entry.m_id, dev, tag, &t_hv_regs.ret);
}

u64 lv1_storage_get_async_status(u64 dev)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.out[0] = 0;
    t_hv_regs.out[1] = 0;
    return (u32)storage_get_async_status(p->m_entry.m_id, dev, &t_hv_regs.out[0], &t_hv_regs.out[1]);
}

u64 lv1_storage_send_device_command(u64 dev, u64 cmd, u64 cmd_addr, u64 cmd_size,
                                    u64 data_addr, u64 data_size)
{
    hvcall_gate gate;
    lpar *p = t_partition;
    t_hv_regs.out[0] = 0;
    return (u32)storage_send_device_command(p->m_entry.m_id, dev, cmd, cmd_addr, cmd_size, data_addr,
                                            data_size, &t_hv_regs.out[0]);
}

HVCALL_RECORD(g_hvcall_245, 245, lv1_storage_read);
HVCALL_RECORD(g_hvcall_246, 246, lv1_storage_write);
HVCALL_RECORD(g_hvcall_248, 248, lv1_storage_send_device_command);
HVCALL_RECORD(g_hvcall_249, 249, lv1_storage_get_async_status);
HVCALL_RECORD(g_hvcall_254, 254, lv1_storage_check_async_status);
HVCALL_RECORD(g_hvcall_250, 250, lv1_storage_create_region);
HVCALL_RECORD(g_hvcall_251, 251, lv1_storage_delete_region);
HVCALL_RECORD(g_hvcall_253, 253, lv1_storage_get_region_acl);
HVCALL_RECORD(g_hvcall_252, 252, lv1_storage_set_region_acl);
