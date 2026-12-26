#define SPIN_LOCK_LATE_LOCK
#include "console.h"
#include "logger.h"
#include "loader_param.h"
#include "cellos_std.h"

logger *g_logger;
static int g_console_base = 10;

stack_frame *get_stack_pointer();

void console_stream::set_base(int base)
{
    g_console_base = base;
}

void logger::dump()
{
    spin_lock::late_lock g(&m_lock);
    while (__builtin_expect(m_read != m_write, 1)) {
        log_record *r = m_read;
        log_record *next = r + 1;
        if (__builtin_expect(next >= m_end, 0))
            next = m_begin;
        m_read = next;
        console_puts("LOG ");
        put_number(r->seq, 10, 0);
        console_puts("\t");
        console_puts(r->name);
        console_puts(":\t");
        put_number(r->value, 16, 16);
        for (int i = 0; i < 2; i++) {
            console_puts(", ");
            put_number(r->args[i], 16, 16);
        }
        console_puts("\n");
    }
}

void put_long(long value)
{
    put_number(value, g_console_base, 0);
}

void abend_too_many_hdec_handlers()
{
    abend("too many hdec handlers");
}

void abend_memory_shortage()
{
    abend("memory shortage");
}

void print_cpu_state()
{
    u64 v;
    console_puts("msr: ");
    __asm__ volatile("mfmsr %0" : "=r"(v));
    put_number(v, 16, 16);
    console_puts("\nsrr0: ");
    __asm__ volatile("mfsrr0 %0" : "=r"(v));
    put_number(v, 16, 16);
    console_puts("\nsrr1: ");
    __asm__ volatile("mfsrr1 %0" : "=r"(v));
    put_number(v, 16, 16);
    console_puts("\ndar: ");
    __asm__ volatile("mfdar %0" : "=r"(v));
    put_number(v, 16, 16);
    console_puts("\ndsisr: ");
    u32 dsisr;
    __asm__ volatile("mfdsisr %0" : "=r"(dsisr));
    put_number(dsisr, 16, 16);
    console_puts("\n");
    stack_frame *f = get_stack_pointer();
    for (u64 i = 0; f != 0; i++) {
        u64 lr = f->lr;
        f = f->back;
        console_puts("frame#");
        put_number(i, 10, 0);
        console_puts(": ");
        put_number(lr, 16, 16);
        console_puts("\n");
    }
}

void configuration_error(const char *msg)
{
    console_puts("CONFIGURATION ERROR: ");
    console_puts(msg);
    console_puts("\n");
    abort();
}

void dump_log()
{
    logger *l = g_logger;
    if (__builtin_expect(l != 0, 1))
        l->dump();
}

logger::logger(u64 *status, u64 count)
{
    u64 size = count * sizeof(log_record);
    m_begin = 0;
    m_end = 0;
    m_write = 0;
    m_read = 0;
    m_begin = (log_record *)std::malloc(size);
    if (__builtin_expect(m_begin == 0, 0)) {
        *status = 1;
        return;
    }
    memset_stub(m_begin, 0, size);
    m_write = m_begin;
    m_read = m_begin;
    m_end = (log_record *)((char *)m_begin + size);
    console_puts("logger@");
    put_number((u64)this, 16, 16);
    console_puts(": \n  buffer address: ");
    put_number((u64)m_begin, 16, 16);
    console_puts(" - ");
    put_number((u64)m_begin + size, 16, 16);
    console_puts("\n  start pointer: ");
    put_number((u64)&m_read, 16, 16);
    console_puts("\n  end pointer: ");
    put_number((u64)&m_write, 16, 16);
    console_puts("\n");
}

void logger_init()
{
    loader_param_table *t = loader_params();
    u64 size = 0;
    loader_param_get(t, "sys.lv1log.size", &size);
    if (__builtin_expect(size == 0, 1))
        return;
    u64 status = 0;
    logger *l = new (std::nothrow) logger(&status, size);
    if (__builtin_expect(l == 0, 0) || __builtin_expect(status != 0, 0))
        abend("memory shortage");
    g_logger = l;
}
