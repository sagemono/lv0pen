#include "rsx_driver.h"

#define RSX_FILE "object/sw_class.cc"

extern sw_class *g_sw_classes[3];
extern sw_class *g_sw_bound[3][8];

u64 sw_class::instance()
{
    return m_instance;
}

u32 sw_class::class_id()
{
    return m_class;
}

u32 sw_class::call(u32 channel, u32 method, u32 data)
{
    RSX_ASSERT(m_handler != 0, 161);
    return m_handler(channel, method, data);
}

bool sw_class::dispatch(u32 channel, u32 cls, u32 subchannel, u32 method, u32 data, int *ok)
{
    int rc;
    RSX_ASSERT(channel <= 2, 48);
    if (method == 0) {
        u32 i;
        sw_class *c;
        for (i = 0; i < 3; i++) {
            c = g_sw_classes[i];
            if (c != 0 && c->m_class == cls)
                break;
        }
        if (i == 3)
            return 0;
        g_sw_bound[channel][subchannel] = c;
        rc = 1;
    } else {
        RSX_ASSERT(subchannel <= 7, 75);
        sw_class *c = g_sw_bound[channel][subchannel];
        if (c == 0)
            return 0;
        *ok = c->call(channel, method, data) == 0;
        rc = 1;
    }
    return rc;
}

void sw_class::release()
{
    *(u32 *)m_instance = 0xFFFFFFFF;
    rsx_get_device()->m_memory->m_object_map->release(m_instance, 1);
    m_instance = ~0UL;
    for (u32 ch = 0; ch < 3; ch++)
        for (int s = 0; s < 8; s++)
            if (g_sw_bound[ch][s] == this)
                g_sw_bound[ch][s] = 0;
    RSX_ASSERT(m_slot <= 2, 145);
    g_sw_classes[m_slot] = 0;
}

void sw_class::init(u32 cls, u32 (*handler)(u32, u32, u32))
{
    m_class = cls;
    m_handler = handler;
    RSX_ASSERT(handler != 0, 94);
    RSX_ASSERT(cls != 0, 95);
    m_slot = 0xFFFFFFFF;
    u32 slot;
    for (slot = 0; slot < 3; slot++)
        if (g_sw_classes[slot] == 0)
            break;
    RSX_ASSERT(slot < 3, 107);
    m_slot = slot;
    RSX_ASSERT(rsx_get_device()->m_memory->m_object_map->allocate(1, &m_instance), 110);
    *(u32 *)m_instance = m_class;
    g_sw_classes[m_slot] = this;
}

u32 sw_class::slot()
{
    return m_slot;
}
