#include "ux_vuart_file.h"

#define VUART_FILE "../src/UX/file_system/vuart/vuart_file.cc"

u8 syscon_vuart_ready();
void ux_usleep(long usec);

static u64 g_vuart_next;
static u64 g_vuart_open;

void vuart_file::pread(void *, u64, u64)
{
}

bool vuart_file::has_exception()
{
    return false;
}

void vuart_file::orphan()
{
    wake(7);
    fs_file::orphan();
}

static inline bool any(long n)
{
    bool none = __builtin_labs(n) <= 0;
    return !none;
}

bool vuart_file::writable()
{
    long sent = 0;
    long room = 0;
    pmpi_get_virtual_uart_param(m_port, 5, (u64 *)&sent);
    pmpi_get_virtual_uart_param(m_port, 6, (u64 *)&room);
    return any(sent ^ room);
}

bool vuart_file::readable()
{
    long n = 0;
    pmpi_get_virtual_uart_param(m_port, 4, (u64 *)&n);
    return any(n);
}

void vuart_file::wake(int kind)
{
    if (m_waiter != 0) {
        m_waiter->notify(this, kind);
        m_waiter = 0;
    }
}

void vuart_file::clear_irq_mask(u64 bits)
{
    m_irq_mask &= ~bits;
    pmpi_set_virtual_uart_param(m_port, 2, m_irq_mask);
}

void vuart_file::set_irq_mask(u64 bits)
{
    m_irq_mask |= bits;
    pmpi_set_virtual_uart_param(m_port, 2, m_irq_mask);
}

int vuart_file::open()
{
    if (m_open_count != 0)
        return -31;
    return fs_file::open();
}

vuart_file::vuart_file(const char *name, u64 size, int kind)
    : fs_file(name, size, 0, 0)
{
    m_port = VUART_NO_PORT;
    m_irq_mask = 0;
    m_connected = 0;
    m_waiter = 0;
    m_kind = kind;
    while (m_port == VUART_NO_PORT) {
        int rc = pmpi_open_virtual_uart(1, g_vuart_next, m_io_max);
        switch (rc) {
        case -2:
            m_error = 13;
            break;
        case 0:
            m_port = g_vuart_next;
            m_error = rc;
            g_vuart_open++;
            g_vuart_next++;
            break;
        case -7:
            m_error = 11;
            if (g_vuart_open > 255) {
                rc = -2;
                m_error = 13;
                break;
            }
            g_vuart_next++;
            continue;
        }
        if (g_vuart_next > 255)
            g_vuart_next = 0;
        if (rc != 0)
            break;
    }
}

int vuart_file::read(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 total = 0;
    if (size != 0) {
        u64 page = g_page_size;
        for (;;) {
            u64 k = p->translate(addr);
            if (k == 0) {
                if (total != 0)
                    break;
                return -256;
            }
            u64 n = 0;
            u64 chunk = ((addr + page) & -page) - addr;
            if (chunk > size - total)
                chunk = size - total;
            int rc = pmpi_read_virtual_uart(m_port, k, chunk, &n);
            if (rc != 0) {
                UX_ERROR(VUART_FILE, 189, "unexpected: pmpi_read_virtual_uart result = %d\n", rc);
                if (total != 0)
                    break;
                return -35;
            }
            if (n != 0) {
                total += n;
                addr += n;
                if (size <= total)
                    break;
                continue;
            }
            if (total != 0)
                break;
            select_waiter *w = new (std::nothrow) select_waiter(
                reinterpret_cast<class PThread *>(current_pthread()));
            if (select_waiter_status(w) != 0)
                return -18;
            int r = wait(w, 1);
            if (w)
                delete w;
            if (r != 0) {
                m_waiter = 0;
                if (r == 2)
                    return -13;
                if (r == 7)
                    return -23;
                UX_ERROR(VUART_FILE, 228, "something happens during wait()\n");
                return -13;
            }
        }
    }
    *done = total;
    return 0;
}

int vuart_file::write(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 total = 0;
    if (size != 0) {
        u64 page = g_page_size;
        do {
            u64 k = p->translate(addr);
            if (k == 0) {
                if (total != 0)
                    break;
                return -256;
            }
            while (m_kind == 1 && !syscon_vuart_ready())
                ux_usleep(380);
            u64 n = 0;
            u64 chunk = ((addr + page) & -page) - addr;
            if (chunk > size - total)
                chunk = size - total;
            int rc = pmpi_write_virtual_uart(m_port, k, chunk, &n);
            if (rc != 0) {
                UX_ERROR(VUART_FILE, 311, "unexpected: pmpi_write_virtual_uart result = %d\n", rc);
                if (total != 0)
                    break;
                return -35;
            }
            if (n != 0) {
                addr += n;
                total += n;
                continue;
            }
            if (total != 0)
                break;
            select_waiter *w = new (std::nothrow) select_waiter(
                reinterpret_cast<class PThread *>(current_pthread()));
            if (select_waiter_status(w) != 0)
                return -18;
            int r = wait(w, 2);
            if (w)
                delete w;
            if (r != 0) {
                m_waiter = 0;
                if (r == 2)
                    return -13;
                if (r == 7)
                    return -23;
                UX_ERROR(VUART_FILE, 348, "something happens during wait()\n");
                return -13;
            }
        } while (size > total);
    }
    *done = total;
    return 0;
}

int vuart_file::wait(select_waiter *w, int kind)
{
    m_waiter = w;
    u8 bits = 0;
    if (kind & 1)
        bits = 2;
    if (kind & 2)
        bits |= 1;
    m_irq_mask |= bits;
    pmpi_set_virtual_uart_param(m_port, 2, m_irq_mask);
    return m_waiter->sleep();
}

vuart_file::~vuart_file()
{
    if (m_port != VUART_NO_PORT) {
        m_irq_mask &= ~7UL;
        pmpi_set_virtual_uart_param(m_port, 2, m_irq_mask);
        g_vuart_dispatch->m_files[m_port] = 0;
        pmpi_close_virtual_uart(1, m_port);
        m_connected = 0;
        m_port = VUART_NO_PORT;
        g_vuart_open--;
    }
}
