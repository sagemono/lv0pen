#include "rsx_driver.h"

#define RSX_FILE "device/audio.cc"

void rsx_eic_raise(rsx_eic *e, u64 a, u64 irq);
u64 rsx_eic_attach(u64 slot, u64 *id);
u64 rsx_eic_detach(u64 slot);
long sub_2DD46C(u32 lpar, u64 base, int page_shift, u64 size, u64 *ea);
long sub_2DD3D8(u32 lpar, u64 ea);

void rsx_audio::route()
{
    rsx_eic_raise(rsx_get_device()->m_eic, 0, 5);
}

u64 rsx_audio::unmap()
{
    if (m_mapped == 0)
        return RSX_ST_NO_ENTRY;
    u64 rc = sub_2DD3D8((u32)rsx_get_device()->m_id, m_mapped);
    if (rc != 0)
        return RSX_ST_NO_ENTRY;
    m_mapped = 0;
    return rc;
}

void rsx_audio::init()
{
    m_base = rsx_get_device()->m_memory->region_base(9);
    m_size = rsx_get_device()->m_memory->region_size(9);
    m_mapped = 0;
    m_shared = (audio_shared *)m_base;
    m_shared->magic = 529;
    rsx_wr32(0x80140, 1);
    RSX_ASSERT(rsx_eic_attach(5, &m_port0) == 0, 51);
    RSX_ASSERT(rsx_eic_attach(4, &m_port1) == 0, 52);
    m_shared->port0 = m_port0;
    m_shared->port1 = m_port1;
}

long rsx_audio::map(u64 *ea, u64 *size)
{
    m_mapped = 0;
    long rc = sub_2DD46C((u32)rsx_get_device()->m_id, m_base, 12, m_size, &m_mapped);
    *ea = m_mapped;
    *size = m_size;
    return rc;
}

void rsx_audio::fini()
{
    if (m_mapped != 0) {
        if (sub_2DD3D8((u32)rsx_get_device()->m_id, m_mapped) == 0)
            m_mapped = 0;
    }
    rsx_eic_detach(5);
    rsx_eic_detach(4);
    m_port0 = ~0UL;
    m_port1 = ~0UL;
}
