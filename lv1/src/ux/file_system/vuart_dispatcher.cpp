#include "ux_vuart_file.h"
#include "cellos_vat.h"

int configure_virtual_uart_irq(u64 *pending, u64 *line);
int connect_plug_line_kernel(u64 irq, u64 line);

vuart_dispatcher::vuart_dispatcher()
    : ux_irq_thread(0)
{
    m_line = 0;
    if (m_status != 0)
        return;
    memset_stub(m_files, 0, sizeof m_files);
    u64 *pending = m_pending;
    u64 *taken = m_taken;
    pending[0] = 0;
    pending[1] = 0;
    pending[2] = 0;
    pending[3] = 0;
    taken[0] = 0;
    taken[1] = 0;
    taken[2] = 0;
    taken[3] = 0;
    configure_virtual_uart_irq(m_pending, &m_line);
    m_status = connect_plug_line_kernel(63 - m_slot, m_line);
    if (m_status != 0)
        return;
    g_vuart_dispatch = this;
}

void vuart_dispatcher::handle()
{
    u64 *pending = m_pending;
    u64 *taken = m_taken;
    u64 p0 = pending[0];
    u64 p1 = pending[1];
    u64 p2 = pending[2];
    u64 p3 = pending[3];
    taken[0] = p0;
    taken[1] = p1;
    taken[2] = p2;
    taken[3] = p3;
    for (;;) {
        int w;
        int bit;
        u64 word;
        u64 *p = taken;
        for (w = 0; w < 4; w++) {
            word = *p;
            bit = cntlzd_long(word);
            p++;
            if (bit <= 63)
                break;
        }
        if (w == 4)
            return;
        m_taken[w] = word & ~(1UL << (63 - bit));
        int port = bit + (w << 6);
        if (port == VUART_NO_PORT)
            return;
        vuart_file *f = m_files[port];
        u64 cause = 0;
        pmpi_get_virtual_uart_param(port, 7, &cause);
        for (int i = 0; i < 3; i++)
        {
            u64 mask = 1UL << i;
            if (cause & mask)
                f->clear_irq_mask(mask);
        }
        f->wake(0);
    }
}
