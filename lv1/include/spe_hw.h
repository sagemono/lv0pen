#ifndef LV1_SPE_HW_H
#define LV1_SPE_HW_H

#include "ref.h"

class spe_hw {
public:
    char pad0[8];
    u64 m_ps;
    u64 m_priv1;
    char pad18[0x28 - 0x18];
    auto_release_object *m_context;

    void clear_interrupt(u64 cls);
    void load_registers(u64 from, u64 to);
    void invalidate_tlb();
    void clear_slbs();
    void clear_interrupt_status();
    void mask_interrupts();
    void wait_all(u64 mask);
    void wait_clear(u64 mask);
    void wait_any(u64 mask);
#ifdef POST_SPU_INIT
    u64 stopped();
#elif defined(SPU_MANAGEMENT_UNIT)
    u64 stopped();
#else
    u32 stopped();
#endif
    void set_allocation(u64 sizes);
    void clear_allocation_enable();
    void release_context();
    void set_context(auto_release_object *c);

#ifdef POST_SPU_INIT
    spe_hw() { }
    spe_hw(int)
    {
        *(u32 *)(pad18 + 8) = 0;
        m_context = 0;
        *(u64 *)pad0 = 0;
        m_ps = 0;
        m_priv1 = 0;
    }
    spe_hw(u64 id, char *ps, char *priv1);
#endif
};

class physical_spe : public spe_hw {
public:
    spe_hw m_hw;

    void reset();

#ifdef POST_SPU_INIT
    physical_spe(const struct spu_info *info, void *partition, int kind, int *status);
    void initialize();
#endif
};

#endif
