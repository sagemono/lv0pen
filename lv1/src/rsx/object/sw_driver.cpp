#include "rsx_driver.h"

#define RSX_FILE "object/sw_driver.cc"

rsx_context *rsx_context_find_by_channel(u32 channel);
void rsx_context__set_flip_owner(rsx_context *c, u32 index, u32 data);
void rsx_set_semaphores(u32 slot, u32 data, int a);
void rsx_fifo__set_mode(rsx_fifo *f, u32 mode);
void rsx_contexts_post(int engine, u32 mask);

struct rsx_context_info {
    char pad0[0x12CC];
    u32 user_irq_arg;
};

static inline rsx_context_info *context_info(rsx_context *c)
{
    return (rsx_context_info *)c->m_info;
}

u32 sw_driver_method(u32 channel, u32 method, u32 data)
{
    switch (method) {
    case 0x400:
        if (data == 0)
            rsx_fifo__set_mode(rsx_get_device()->m_fifo, 2);
        else if (data == 1)
            rsx_fifo__set_mode(rsx_get_device()->m_fifo, 1);
        return true;
    case 0x200: rsx_set_semaphores(0, data, 0); return true;
    case 0x204: rsx_set_semaphores(1, data, 0); return true;
    case 0x208: rsx_set_semaphores(2, data, 0); return true;
    case 0x20C: rsx_set_semaphores(3, data, 0); return true;
    case 0x210: rsx_set_semaphores(4, data, 0); return true;
    case 0x214: rsx_set_semaphores(5, data, 0); return true;
    case 0x218: rsx_set_semaphores(6, data, 0); return true;
    case 0x21C: rsx_set_semaphores(7, data, 0); return true;
    case 0x220: rsx_set_semaphores(8, data, 0); return true;
    case 0x224: rsx_set_semaphores(9, data, 0); return true;
    case 0x228: rsx_set_semaphores(10, data, 0); return true;
    case 0x22C: rsx_set_semaphores(11, data, 0); return true;
    case 0x230: rsx_set_semaphores(12, data, 0); return true;
    case 0x234: rsx_set_semaphores(13, data, 0); return true;
    case 0x238: rsx_set_semaphores(14, data, 0); return true;
    case 0x23C: rsx_set_semaphores(15, data, 0); return true;
    case 0x920:
        rsx_get_device()->m_video->flip(channel, 0, data);
        return true;
    case 0x924:
        rsx_get_device()->m_video->flip(channel, 1, data);
        return true;
    case 0x930:
        rsx_get_device()->m_video->set_head_820(0, data);
        return true;
    case 0x934:
        rsx_get_device()->m_video->set_head_820(1, data);
        return true;
    case 0x940:
    case 0x944:
    case 0x948:
    case 0x94C:
    case 0x950:
    case 0x954:
    case 0x958:
    case 0x95C: {
        rsx_context *c = rsx_context_find_by_channel(channel);
        if (c != 0)
            rsx_context__set_flip_owner(c, (method - 0x940) / 4, data);
        return true;
    }
    case 0xB00:
    case 0xB04: {
        rsx_context *c = rsx_context_find_by_channel(channel);
        if (c == 0)
            return true;
        rsx_context_info *i = context_info(c);
        RSX_ASSERT(i != 0, 107);
        i->user_irq_arg = data;
        rsx_contexts_post(7, 1 << channel);
        return method != 0xB04;
    }
    case 0xF00:
        rsx_get_device()->m_graph->wait_idle_and_kick(channel);
        return true;
    case 0xF04:
        rsx_fifo__set_mode(rsx_get_device()->m_fifo, data);
        return true;
    case 0xF08:
        rsx_get_device()->m_events->post(769, rsx_rd32(0x2100), 0, 0, 0, 0);
        return true;
    }
    return true;
}
