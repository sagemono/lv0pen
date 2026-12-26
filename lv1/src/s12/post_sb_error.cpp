#include "iosys_ioif.h"
#include "iosys_pci.h"
#include "io_allocater.h"
#include "cellos_std.h"

class sb_error_handler {
public:
    ioif *m_io;
    ioif_irq *m_irqs[6];

    virtual ~sb_error_handler();
    int request_irqs();
    static long sberr(void *bridge);
    static long pciexc_internal(void *);
    static long pciexc_serr(void *);
    static long epcic_internal(void *);
    static long epcic_serr(void *);
};

int sb_error_handler::request_irqs()
{
    int n = 0;
    ioif_irq *irq;

    irq = new (std::nothrow) ioif_irq(sberr, (void *)1, 30);
    if (irq != 0) {
        n++;
        m_irqs[0] = irq;
    }
    irq = new (std::nothrow) ioif_irq(sberr, (void *)0, 29);
    if (irq != 0) {
        n++;
        m_irqs[1] = irq;
    }
    if (!m_io->is_chip_type4()) {
        irq = new (std::nothrow) ioif_irq(epcic_internal, 0, 6);
        if (irq != 0) {
            n++;
            m_irqs[2] = irq;
        }
        irq = new (std::nothrow) ioif_irq(epcic_serr, 0, 55);
        if (irq != 0) {
            n++;
            m_irqs[3] = irq;
        }
    }
    if (!m_io->is_chip_type1())
        return n;
    irq = new (std::nothrow) ioif_irq(pciexc_internal, 0, 4);
    if (irq != 0) {
        n++;
        m_irqs[4] = irq;
    }
    irq = new (std::nothrow) ioif_irq(pciexc_serr, 0, 60);
    if (irq != 0) {
        n++;
        m_irqs[5] = irq;
    }
    return n;
}

static inline volatile u32 *scc_reg(iosys_mapped_region *w, u64 off)
{
    return (volatile u32 *)((w->m_ea + off) | 0x8000000000000000UL);
}

void sb_dma_device::setup()
{
    if (m_state != 0)
        return;
    m_dev = m_io->device(m_slot);
    m_dev->map_mmio_slot_locked(0, &m_win_regs, 0);
    m_dev->map_mmio_slot_locked(1, &m_ctl_regs, 0);
    m_dev->map_mmio_slot_locked(2, (iosys_mapped_region **)&m_48, 0);
    iosys_mapped_region *win = m_win_regs;
    iosys_mapped_region *ctl = m_ctl_regs;
    iosys_mapped_region *dma = (iosys_mapped_region *)m_48;
    m_56 = win->bus_address();
    m_80 = win->m_ea;
    m_200 = win->m_ea;
    m_64 = ctl->bus_address();
    m_88 = ctl->m_ea;
    m_208 = ctl->m_ea + 0xF00;
    m_216 = (u32 *)(ctl->m_ea + 0x800);
    m_72 = dma->bus_address();
    m_232 = dma->m_ea + 144;
    m_224 = (u32 *)(dma->m_ea + 0x800);
    m_96 = dma->m_ea;
}

void sb_dma_device::pair(sb_dma_device *b)
{
    sb_dma_device *a = this;
    volatile u32 *ckb = scc_reg(b->m_ctl_regs, 0xFF0);
    volatile u32 *cka = scc_reg(a->m_ctl_regs, 0xFF0);
    u32 va = *cka | 0x40000;
    u32 vb = *ckb | 0x40000;
    *cka = va;
    *ckb = vb;
    iosys_udelay(20);
    *scc_reg(b->m_ctl_regs, 0xFF0) = vb & ~0x40000;
    *scc_reg(a->m_ctl_regs, 0xFF0) = va & ~0x40000;
}

int sb_dma_device::start()
{
    int rc = 0;
    if (m_state == 0) {
        int r;
        if ((*m_216 & 0x20000000) == 0) {
            clock_off();
            r = reset();
        } else {
            *scc_reg(m_ctl_regs, 0xFF0) = 0;
            clock_off();
            (void)*scc_reg(m_ctl_regs, 0xF54);
            r = reset();
        }
        rc = 9;
        if (r == 0) {
            rc = 0;
            volatile u32 *r = m_216;
            volatile u32 *dma = (u32 *)m_232;
            volatile u32 *ctl = m_224;
            u64 win = m_win_regs->m_ea;
            m_state = 1;
            r[1] = 0xB0000000;
            r[3] = 3;
            r[4] = ~0x300U;
            ctl[1] = 0x10000000;
            *scc_reg(m_ctl_regs, 0xF00) = 0;
            *(volatile u32 *)((win + 16) | 0x8000000000000000UL) = 31;
            *(volatile u32 *)((win + 20) | 0x8000000000000000UL) = 31;
            *(volatile u32 *)((win + 24) | 0x8000000000000000UL) = 31;
            *(volatile u32 *)((win + 28) | 0x8000000000000000UL) = 31;
            *(volatile u32 *)((win + 32) | 0x8000000000000000UL) = 31;
            *(volatile u32 *)((win + 36) | 0x8000000000000000UL) = 31;
            dma[1] = 0x1000020;
            dma[3] = 1;
        }
    }
    return rc;
}
