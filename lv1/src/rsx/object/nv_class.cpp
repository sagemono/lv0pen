#include "rsx_driver.h"

#define RSX_FILE "object/nv_class.cc"

u32 nv_class::handle()
{
    return m_handle;
}

u64 nv_class::instance()
{
    return m_instance;
}

u32 nv_class::instance_size()
{
    return 32;
}

void nv_class::release()
{
    u32 off = rsx_get_device()->m_memory->offset(m_instance);
    volatile u32 *p = (volatile u32 *)(g_rsx_ramin.base + off);
    p[0] &= 0;
    p[1] &= 0;
    p[2] &= 0;
    p[3] &= 0;
    p[4] &= 0;
    rsx_get_device()->m_memory->m_object_map->release(m_instance, 1);
    m_instance = ~0UL;
}

void nv_class::init(u32 cls, u32 handle)
{
    m_class = cls;
    m_handle = handle;
    RSX_ASSERT(rsx_get_device()->m_memory->m_object_map->allocate(1, &m_instance), 52);
    u32 off = rsx_get_device()->m_memory->offset(m_instance);
    u32 w0 = cls & 0xFFFF;
    u32 w1;
    switch (cls) {
    case 48:
    case 12386:
    case 12446:
    case 16535:
        w1 = 0;
        break;
    case 12425:
    case 12426:
        w1 = 0x18000000;
        break;
    case 57:
        w0 |= 0x2000000;
        w1 = 0;
        break;
    default:
        RSX_ASSERT(0, 98);
    }
    volatile u32 *p = (volatile u32 *)(g_rsx_ramin.base + off);
    p[0] = (p[0] & 0) | w0;
    p[1] = (p[1] & 0) | w1;
    p[2] = (p[2] & 0) | 0x1000000;
    p[3] &= 0;
    p[4] &= 0;
}
