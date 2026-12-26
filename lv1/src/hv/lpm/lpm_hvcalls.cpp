#define LPM_HVCALLS
#define SPIN_LOCK_LATE_LOCK
#define SPIN_LOCK_PTR_ARG
#define SPIN_LOCK_PLAIN_DTOR
#define PPE_CONTEXT_OF_TLS
#include "lpm.h"
#include "ref.h"
#include "ppe_context.h"
#include "cellos_std.h"
#include "loader_param.h"
#include "console.h"

static inline void release_early(spin_lock::lock &g)
{
    spin_lock *l = g.m_lock;
    u32 msr = g.m_msr;
    __asm__ volatile("lwsync" ::: "memory");
    l->m_word = 0;
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr));
    g.m_held = false;
}

u64 lv1_construct_lpm(u64 node_id, u64 tb_type, u64 arg3, u64 mode,
                      u64 tb_addr, u64 tb_size)
{
    hvcall_gate gate;
    if (__builtin_expect(!lpm_platform_allows(), 0))
        return LV1_STATUS(0, LV1_CONDITION_NOT_SATISFIED);
    u32 node = (u32)node_id;
    lpm_node_info *info = lpm_node_info_of(node);
    if (__builtin_expect(info == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 base = info->m_base;

    lpm_privileges p;
    p.m_p10 = false;
    p.m_count = 0;
    p.m_p0 = false;
    p.m_mask = 0;
    p.m_p1 = false;
    p.m_p2 = false;
    p.m_p3 = false;
    p.m_p4 = false;
    p.m_p5 = false;
    p.m_p6 = false;
    p.m_p7 = false;
    p.m_p8 = false;
    p.m_p9 = false;
    lpm_get_privileges(node, &p);
    lpar *part = t_partition;
    if (__builtin_expect(p.m_mask != part->m_entry.m_id, 0) || __builtin_expect(!p.m_p0, 0))
        return LV1_STATUS(1, LV1_DENIED_BY_POLICY);
    if (__builtin_expect(lpm_holder_get(&g_lpm_holder) != 0, 0))
        return LV1_STATUS(1, LV1_DUPLICATE_ENTRY);

    u64 status = 0;
    lpm *o = new (std::nothrow) lpm(&status, part, node, base);
    bool made = o != 0;
    if (made && status != 0)
        lpm_detach(o, 0);
    lpm_trace *t = 0;
    if (made && status == 0) {
        lpm_trace_request req;
        req.m_node = 0;
        req.m_tb_type = 0;
        req.m_pad28 = 0;
        req.m_b31 = false;
        req.m_node = o->m_node_id;
        req.m_pad20 = 0;
        req.m_b30 = false;
        req.m_arg3 = arg3;
        req.m_tb_addr = tb_addr;
        req.m_tb_size = tb_size;
        req.m_tb_type = (u32)tb_type;
        t = lpm_make_trace(&status, o, lpm_make_trace_config(&req, mode));
        if (__builtin_expect(tb_type != 0, 1) && __builtin_expect(t == 0, 0) && status == 0)
            status = 1;
        if (__builtin_expect(status != 0, 0))
            lpm_detach(o, 1);
    } else if (!made && status == 0) {
        status = 1;
    }

    switch (status) {
    case 0:
        break;
    case 1:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case 8:
    case LPM_MAP_TAG + 1:
        return LV1_STATUS(2, LV1_NO_ENTRY);
    case LPM_MAP_TAG + 2:
        return LV1_STATUS(48, LV1_ILLEGAL_PARAMETER);
    case LPM_MAP_TAG + 3:
        return LV1_STATUS(8, LV1_ILLEGAL_PARAMETER);
    case LPM_MAP_TAG + 4:
        return LV1_STATUS(16, LV1_ALIGNMENT_ERROR);
    case LPM_MAP_TAG + 5:
        return LV1_STATUS(32, LV1_ALIGNMENT_ERROR);
    case 0xb641446d735d8401UL:
        return LV1_STATUS(3, LV1_DENIED_BY_POLICY);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }

    u64 size = 0;
    if (t != 0) {
        status = lpm_attach_trace(o, t);
        size = t->m_buffer->m_size;
    }
    spe_hang_stop((long)(int)node_id);
    {
        void **slot = (void **)&part->m_objects.at(o->m_entry.m_id);
        void *old;
        if (made)
            o->add_ref();
        __asm__ volatile("1: ldarx %0,0,%1\n\tstdcx. %2,0,%1\n\tbne- 1b"
                         : "=&r"(old) : "r"(slot), "r"(o) : "cr0", "memory");
        if (old != 0)
            ((auto_release_object *)old)->release();
    }
    o->m_regs.reset();
    t_hv_thread.out[2] = size;
    t_hv_thread.out[0] = o->m_entry.m_id;
    t_hv_thread.out[1] = 0;
    return 0;
}

u64 lv1_set_lpm_interrupt_mask(u64, u64, u64)
{
    hvcall_gate gate;
    return LV1_STATUS(0, LV1_NOT_IMPLEMENTED);
}

u64 lv1_copy_lpm_trace_buffer(u64 lpm_id, u64 offset, u64 size)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    u32 state = o->m_state;
    if (__builtin_expect(state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(state != 0, 0))
        return LV1_STATUS(1, LV1_WRONG_STATE);
    counted<lpm_trace> t(o->m_trace);
    release_early(g);
    if (__builtin_expect(t.get() == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 copied = 0;
    switch (t->copy_out(offset, size, &copied)) {
    case 0:
        t_hv_thread.out[0] = copied;
        return 0;
    case 6:
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

u64 lv1_destruct_lpm(u64 lpm_id)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    if (__builtin_expect(o->m_state != 0, 0))
        return LV1_STATUS(1, LV1_WRONG_STATE);
    int node = o->m_node_id;
    if (lpm_detach(o, 1) != 0)
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    {
        spin_lock::late_lock g(&o->m_regs.m_lock);
        o->m_regs.detach(&g);
    }
    lpm_release_node(node);
    return 0;
}

u64 lv1_set_lpm_spr_trigger(u64 lpm_id, u64 value)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 spr = lpm_mfspr_trigger();
    lpm_mtspr_trigger((spr & ~LPM_SPR_TRIGGER_MASK) | (value & LPM_SPR_TRIGGER_MASK));
    return 0;
}

u64 lv1_set_lpm_signal(u64 lpm_id, u64 group, u64 bus_select,
                       u64 signal_select, u64 attr1, u64 attr2, u64 attr3)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    lpm_signal_setting req;
    lpm_signal_setting cur;
    req.m_signal = bus_select;
    req.m_x08 = signal_select;
    req.m_x10 = attr1;
    req.m_x18 = attr2;
    req.m_x20 = attr3;
    u64 rc;
    switch (group) {
    case 0:
        rc = lpm_signal_none(o);
        break;
    case 1 ... 15: {
        if (attr1 > 1)
            return LV1_STATUS(16, LV1_ILLEGAL_PARAMETER);
        lpar_object *spe = 0;
        if (attr1 == 1) {
            spe = find_class_object(attr2, g_logical_spe_class);
            if (spe == 0)
                return LV1_STATUS(32, LV1_ILLEGAL_PARAMETER);
            lpm_hw *hw = ((lpm_spe_view *)spe)->m_hw;
            if (hw == t_hv_thread.m_lpm)
                req.m_bit = ((u32 *)hw->m_lock)[1];
            req.m_x30 = (u64)hw;
        } else {
            if (attr2 != 0)
                return LV1_STATUS(32, LV1_ILLEGAL_PARAMETER);
            if (sub_2BF33C(0) == 0)
                return LV1_STATUS(32, LV1_ILLEGAL_PARAMETER);
            req.m_bit = attr2;
            req.m_x30 = (u64)t_hv_thread.m_lpm;
        }
        rc = lpm_signal_set_ppe(o, group, spe, &req, &cur);
        break;
    }
    case 16 ... 24: {
        if (attr1 > 1)
            return LV1_STATUS(16, LV1_ILLEGAL_PARAMETER);
        if (attr1 == 0 && attr2 > 7)
            return LV1_STATUS(32, LV1_ILLEGAL_PARAMETER);
        u64 reserved = 0;
        if (!loader_param_get(loader_params(), "be.0.spu.faultbm", &reserved)) {
            console_puts("Can't get loader parameter = ");
            console_puts("be.0.spu.faultbm");
            console_puts("\n");
            abort();
        }
        if (attr1 == 0) {
            if (((reserved >> (7 - attr2)) & 1) != 0)
                return LV1_STATUS(32, LV1_ILLEGAL_PARAMETER);
            req.m_bit = attr2;
        }
        lpar_object *spe = 0;
        if (attr1 == 1) {
            spe = find_class_object(attr2, g_logical_spe_class);
            if (spe == 0)
                return LV1_STATUS(32, LV1_ILLEGAL_PARAMETER);
            u64 **p = ((lpm_spe_view *)spe)->m_x70;
            if (*p != 0)
                req.m_bit = **p;
        }
        rc = lpm_signal_set_spe(o, group, spe, &req, &cur);
        break;
    }
    case 25 ... 60:
        rc = lpm_signal_set(o, group, &req, &cur);
        break;
    default:
        return LV1_STATUS(2, LV1_NO_ENTRY);
    }
    switch (rc) {
    case 0:
        return 0;
    case 1:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case LPM_SIGNAL_TAG + 1:
        return LV1_STATUS(4, LV1_ILLEGAL_PARAMETER);
    case LPM_SIGNAL_TAG + 2:
        return LV1_STATUS(8, LV1_ILLEGAL_PARAMETER);
    case LPM_SIGNAL_TAG + 3:
        return LV1_STATUS(16, LV1_ILLEGAL_PARAMETER);
    case LPM_SIGNAL_TAG + 4:
        return LV1_STATUS(32, LV1_ILLEGAL_PARAMETER);
    case LPM_SIGNAL_TAG + 5:
        return LV1_STATUS(64, LV1_ILLEGAL_PARAMETER);
    case LPM_PRESENT_TAG + 2:
        return LV1_STATUS(2, LV1_UNSUPPORTED_PARAMETER);
    case LPM_PRESENT_TAG + 3:
    case LPM_PRESENT_TAG + 4:
        return LV1_STATUS(48, LV1_DENIED_BY_POLICY);
    case LPM_PRESENT_TAG + 6:
        return LV1_STATUS(1, LV1_NO_ENTRY);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

u64 lv1_stop_lpm(u64 lpm_id)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    switch (lpm_check_stopped(o)) {
    case 0:
        break;
    case 5:
        return LV1_STATUS(1, LV1_WRONG_STATE);
    case LPM_NOT_PRESENT:
        return LV1_STATUS(1, LV1_NO_ENTRY);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
    u64 self = (u64)&t_hv_thread;
    lpm_hw *hw = ((hv_thread_lpm *)self)->m_lpm;
    {
        spin_lock::lock g(hw->m_lock);
        hw->m_control &= ~0x80000000u;
    }
    u64 bytes = 0;
    if (__builtin_expect(o->m_trace != 0, 0))
        bytes = o->m_trace->m_buffer->m_bytes;
    ((hv_thread_lpm *)self)->out[0] = bytes;
    return 0;
}

u64 lv1_start_lpm(u64 lpm_id)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    switch (lpm_check_running(o)) {
    case 0:
        break;
    case 5:
        return LV1_STATUS(1, LV1_WRONG_STATE);
    case LPM_NOT_PRESENT:
        return LV1_STATUS(1, LV1_NO_ENTRY);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
    lpm_hw *hw = t_hv_thread.m_lpm;
    spin_lock::lock g(hw->m_lock);
    hw->m_control |= 0x80000000u;
    return 0;
}

u64 lv1_set_lpm_counter(u64 lpm_id, u64 counter_01, u64 mask_01,
                        u64 counter_23, u64 mask_23)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u64 old0, old1, old2, old3;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        old0 = o->m_regs.read(&gr, LPM_REG_PM_COUNTER + 0);
        old1 = o->m_regs.read(&gr, LPM_REG_PM_COUNTER + 1);
        old2 = o->m_regs.read(&gr, LPM_REG_PM_COUNTER + 2);
        old3 = o->m_regs.read(&gr, LPM_REG_PM_COUNTER + 3);
        o->m_regs.modify(&gr, LPM_REG_PM_COUNTER + 0,
                         (u32)(counter_01 >> 32), (u32)(mask_01 >> 32));
        o->m_regs.modify(&gr, LPM_REG_PM_COUNTER + 1,
                         (u32)counter_01, (u32)mask_01);
        o->m_regs.modify(&gr, LPM_REG_PM_COUNTER + 2,
                         (u32)(counter_23 >> 32), (u32)(mask_23 >> 32));
        o->m_regs.modify(&gr, LPM_REG_PM_COUNTER + 3,
                         (u32)counter_23, (u32)mask_23);
    }
    release_early(g);
    t_hv_thread.out[0] = ((u64)old0 << 32) + old1;
    t_hv_thread.out[1] = ((u64)old2 << 32) + old3;
    return 0;
}

u64 lv1_set_lpm_debug_bus_control(u64 lpm_id, u64 value, u64 mask)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u32 old;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        old = o->m_regs.modify(&gr, LPM_REG_DEBUG_BUS_CTL, (u32)value, (u32)mask);
    }
    release_early(g);
    t_hv_thread.out[0] = old;
    return 0;
}

u64 lv1_set_lpm_group_control(u64 lpm_id, u64 value, u64 mask)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u32 old;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        old = o->m_regs.modify(&gr, LPM_REG_GROUP_CONTROL, (u32)value, (u32)mask);
    }
    release_early(g);
    t_hv_thread.out[0] = old;
    return 0;
}

u64 lv1_set_lpm_counter_control(u64 lpm_id, u64 counter, u64 value, u64 mask)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(counter > 7, 0))
        return LV1_STATUS(2, LV1_NO_ENTRY);
    u32 old;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        old = o->m_regs.modify(&gr, LPM_REG_PM07_CONTROL + counter,
                               (u32)value, (u32)mask);
    }
    release_early(g);
    t_hv_thread.out[0] = old;
    return 0;
}

u64 lv1_set_lpm_trigger_control(u64 lpm_id, u64 value, u64 mask)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u32 old;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        old = o->m_regs.modify(&gr, LPM_REG_PM_START_STOP, (u32)value, (u32)mask);
    }
    release_early(g);
    t_hv_thread.out[0] = old;
    return 0;
}

u64 lv1_set_lpm_interval(u64 lpm_id, u64 value, u64 mask)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u32 old;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        o->m_regs.read(&gr, LPM_REG_PM_INTERVAL);
        old = o->m_regs.modify(&gr, LPM_REG_PM_INTERVAL, (u32)value, (u32)mask);
    }
    release_early(g);
    t_hv_thread.out[0] = old;
    return 0;
}

template <class Owner> class owner_lock : public spin_lock::lock {
public:
    owner_lock(spin_lock *l)
    {
        m_lock = l;
        m_msr = 0;
        m_held = true;
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        __asm__("" : : "m"(*this));
        m_msr = msr;
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
    }
};

u64 lv1_set_lpm_general_control(u64 lpm_id, u64 control, u64 control_mask,
                                u64 alt_control, u64 alt_mask)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    owner_lock<lpm> g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(o->m_trace.m_ptr == 0, 0) && (control & 0x30000000) != 0)
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);

    lpm_privileges p;
    p.m_count = 0;
    p.m_p10 = false;
    p.m_p0 = false;
    p.m_p1 = false;
    p.m_p2 = false;
    p.m_p3 = false;
    p.m_p4 = false;
    p.m_p5 = false;
    p.m_p6 = false;
    p.m_p7 = false;
    p.m_p8 = false;
    p.m_p9 = false;
    p.m_mask = 0;
    lpm_get_privileges(o->m_node_id, &p);

    u64 denied = 0;
    if (__builtin_expect(!p.m_p4, 1))
        denied = 0x40000;
    if (__builtin_expect(!p.m_p7, 0))
        denied |= 0x4000;
    if (__builtin_expect(!p.m_p8, 0))
        denied |= 0x2000;
    if (__builtin_expect(!p.m_p9, 0))
        denied |= 0x400;
    if (__builtin_expect(!p.m_p10, 0))
        denied |= 0x200;

    u64 reserved = 0xb0020000;
    if (__builtin_expect(o->m_trace.m_ptr != 0, 1)) {
        reserved = 0x80020000;
        if (o->m_trace.m_ptr->m_buffer->m_mode == 1)
            reserved = 0x80028000;
    }
    if (__builtin_expect((control & denied) != 0, 0))
        return LV1_STATUS(2, LV1_DENIED_BY_POLICY);

    u64 old_alt = o->m_hid0;
    o->m_hid0 = (alt_control & alt_mask) | (old_alt & ~alt_mask);
    lpm_mtspr_hid0((lpm_mfspr_hid0() & ~LPM_HID0_TRACE)
                   | lv1_hid0_lpm_field(o->m_hid0));

    u64 allowed = control & ~(denied | reserved);
    u32 newctl = (o->m_control & ~(u32)control_mask)
               | (u32)(control_mask & allowed);
    o->m_control = newctl;
    {
        lpm_hw *hw = t_hv_thread.m_lpm;
        owner_lock<lpm_hw> gh(hw->m_lock);
        hw->m_control = newctl;
        ppe_context::of(hw->m_tp[0])->m_flags[10] = (newctl & 0x4000) != 0;
        ppe_context::of(hw->m_tp[1])->m_flags[10] = (newctl & 0x2000) != 0;
    }
    u32 old;
    {
        owner_lock<lpm_regs> gr(&o->m_regs.m_lock);
        old = o->m_regs.modify(&gr, LPM_REG_PM_CONTROL, (u32)allowed,
                               (u32)control_mask & ~0x6000u);
    }
    g.release();
    t_hv_thread.out[0] = old;
    t_hv_thread.out[1] = old_alt;
    return 0;
}

u64 lv1_get_lpm_interrupt_status(u64 lpm_id)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    u32 status;
    {
        spin_lock::late_lock gr(&o->m_regs.m_lock);
        status = o->m_regs.read(&gr, LPM_REG_PM_STATUS);
    }
    release_early(g);
    t_hv_thread.out[0] = status;
    return 0;
}

u64 lv1_delete_lpm_event_bookmark(u64 lpm_id, u64 kind, u64 id)
{
    hvcall_gate gate;
    const linear_table_detail::table *objects = &t_partition->m_objects;
    lpm *o = find_lpm(objects, lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(o->m_trace == 0, 0))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(kind > 1, 0))
        return LV1_STATUS(2, LV1_NO_MATCH);
    lpar_object *t;
    switch (kind) {
    case 0:
        t = find_class_object(objects, id, g_logical_ppe_class);
        if (__builtin_expect(t == 0, 0))
            return LV1_STATUS(4, LV1_NO_ENTRY);
        break;
    case 1:
        t = find_class_object(objects, id, g_logical_spe_class);
        if (__builtin_expect(t == 0, 0))
            return LV1_STATUS(4, LV1_NO_ENTRY);
        break;
    default:
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    }
    long rc = o->m_bookmarks->remove(t->m_entry.m_id);
    release_early(g);
    if (rc == 0)
        return 0;
    if (rc == 3)
        return LV1_STATUS(6, LV1_NO_ENTRY);
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

u64 lv1_add_lpm_event_bookmark(u64 lpm_id, u64 kind, u64 id, u64 value,
                               u64 mode)
{
    hvcall_gate gate;
    const linear_table_detail::table *objects = &t_partition->m_objects;
    lpm *o = find_lpm(objects, lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    if (__builtin_expect(o->m_state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(o->m_trace == 0, 0))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    if (__builtin_expect(kind > 1, 0))
        return LV1_STATUS(2, LV1_NO_MATCH);
    u64 status;
    void *made;
    lpm_bookmark req;
    switch (kind) {
    case 0: {
        lpar_object *t = find_class_object(objects, id, g_logical_ppe_class);
        if (__builtin_expect(t == 0, 0))
            return LV1_STATUS(4, LV1_NO_ENTRY);
        status = 0;
        req.m_kind = 0;
        req.m_id = id;
        req.m_value = value;
        req.m_mode = (unsigned short)mode;
        made = o->m_bookmarks->add_ppe(&status, t, &req);
        break;
    }
    case 1: {
        lpar_object *t = find_class_object(objects, id, g_logical_spe_class);
        if (__builtin_expect(t == 0, 0))
            return LV1_STATUS(4, LV1_NO_ENTRY);
        status = 0;
        req.m_kind = 1;
        req.m_id = id;
        req.m_value = value;
        req.m_mode = (unsigned short)mode;
        made = o->m_bookmarks->add_spe(&status, t, &req);
        break;
    }
    default:
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER);
    }
    release_early(g);
    switch (status) {
    case 0:
        if (__builtin_expect(made == 0, 0))
            return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
        return 0;
    case 1:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case 4:
        return LV1_STATUS(6, LV1_DUPLICATE_ENTRY);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}

u64 lv1_lpm_hcall_243(u64 lpm_id, u64 b, u64 c, u64 a, u64 e)
{
    hvcall_gate gate;
    lpm *o = find_lpm(lpm_id);
    if (__builtin_expect(o == 0, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    counted<lpm> h(o);
    spin_lock::lock g(&o->m_lock);
    u32 state = o->m_state;
    if (__builtin_expect(state == 4, 0))
        return LV1_STATUS(1, LV1_NO_ENTRY);
    if (__builtin_expect(state != 0, 0))
        return LV1_STATUS(1, LV1_WRONG_STATE);
    counted<lpm_trace> t(o->m_trace);
    release_early(g);
    if (__builtin_expect(t.get() == 0, 0) || __builtin_expect(t->m_buffer->m_mode != 2, 0))
        return LV1_STATUS(1, LV1_NO_MATCH);
    long handle = t->m_buffer->m_handle;
    u64 out = 0;
    lpm_trace_map req;
    req.m_a = a;
    req.m_b = b;
    req.m_c = c;
    req.m_d = 0;
    req.m_e = e;
    u64 rc = t->map(&req, &out);
    switch (rc) {
    case 0:
        t_hv_thread.out[0] = handle;
        return 0;
    case 1:
        return LV1_STATUS(0, LV1_RESOURCE_SHORTAGE);
    case LPM_MAP_TAG + 4:
        return LV1_STATUS(6, LV1_ALIGNMENT_ERROR);
    case LPM_MAP_TAG + 5:
        return LV1_STATUS(8, LV1_ALIGNMENT_ERROR);
    case LPM_MAP_TAG + 6:
        return LV1_STATUS(16, LV1_ILLEGAL_PARAMETER);
    case LPM_MAP_TAG + 7:
        return LV1_STATUS(12, LV1_ILLEGAL_PARAMETER);
    case LPM_MAP_TAG + 8:
        return LV1_STATUS(10, LV1_ILLEGAL_PARAMETER);
    default:
        return LV1_STATUS(0, LV1_INTERNAL_ERROR);
    }
}
