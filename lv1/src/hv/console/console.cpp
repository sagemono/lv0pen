#include "console.h"
#include "loader_param.h"

static log_buffer g_log;
static char g_log_space[1024];
static log_buffer *g_console_log;
static int g_console_mode = -1;

log_buffer *console_log()
{
    return g_console_log;
}

void console_log_init(u64 size, char *buf)
{
    if (size == 0) {
        g_log.init(1024, g_log_space);
        g_console_log = &g_log;
    } else {
        g_log.init(size, buf);
        g_console_log = &g_log;
    }
}

extern "C" void abort_returning() __asm__("abort");

static inline unsigned int mfpvr()
{
    unsigned int pvr;
    __asm__ volatile("mfpvr %0" : "=r"(pvr));
    return pvr;
}

void console_write(const char *buf, u64 len)
{
    char obsolete[] = "old syscon mode is obsoluted.";
    if (__builtin_expect(mfpvr() == 0x00700000, 0)) {
        register u64 r3 __asm__("r3") = 0;
        register const char *r4 __asm__("r4") = buf;
        register u64 r5 __asm__("r5") = len;
        register u64 r6 __asm__("r6") = 1;
        __asm__ volatile(".long 0x000EAEB0" : "+r"(r3) : "r"(r4), "r"(r5), "r"(r6) : "memory");
        return;
    }
    if (g_console_mode == -1) {
        u64 mode = 0;
        loader_param_get(loader_params(), "sys.lv1console.mode", &mode);
        if (mode > 2) {
            mode = 0;
            g_console_mode = 0;
        } else if (mode == 1 && rsx_console_enabled())
            g_console_mode = 0;
        else
            g_console_mode = mode;
    }
    switch (g_console_mode) {
    default:
        if (get_physical_console() != 0) {
            get_physical_console()->write(buf, len);
            return;
        }
        break;
    case 2:
        serial_write(buf, len);
        return;
    case 1:
        serial_write(obsolete, sizeof obsolete);
        abort_returning();
        break;
    }
    if (g_console_log->m_data == 0)
        return;
    while (len != 0) {
        u64 written = 0;
        g_console_log->write(buf, len, &written);
        len -= written;
        buf += written;
    }
}

inline __attribute__((used)) void put_char(char c)
{
    console_write(&c, 1);
}

void console_puts(const char *s)
{
    console_write(s, strlen(s));
}

static inline const int &min_int(const int &a, const int &b)
{
    if (b < a)
        return b;
    return a;
}

void put_number(u64 value, int base, int width)
{
    int i = width - 64;
    while (__builtin_expect(i > 0, 0)) {
        i--;
        put_char('0');
    }
    if (width <= 0 && value == 0) {
        put_char('0');
        return;
    }
    int n = min_int(width, 64);
    {
        char buf[64];
        u64 v = value;
        char *p = buf + sizeof buf;
        while (n-- > 0 || v != 0) {
            *--p = "0123456789abcdef"[v % base];
            v /= base;
        }
        console_write(p, buf + sizeof buf - p);
    }
}

void dump_stack_trace(stack_frame *sp)
{
    u64 i = 0;
    while (sp) {
        stack_frame *f = sp;
        sp = sp->back;
        u64 lr = f->lr;
        console_puts("  #");
        put_number(i++, 10, 0);
        console_puts(": ");
        put_number(lr, 16, 16);
        console_puts("\n");
    }
}

void abend_assertion(const char *expr, const char *file, unsigned int line,
                     const char *function, stack_frame *sp, u64 *gprs)
{
    console_puts("ABEND: assertion failed:");
    console_puts(function);
    console_puts(":");
    console_puts(file);
    console_puts(":");
    put_number(line, 10, 0);
    console_puts(": ");
    console_puts(expr);
    for (int i = 0; i < 32; i++) {
        if ((i & 3) == 0)
            console_puts("\nGPR ");
        else
            console_puts(" ");
        if (i == 1)
            put_number((u64)sp, 16, 16);
        else if ((unsigned int)(i - 3) <= 3)
            console_puts("????????????????");
        else
            put_number(gprs[i], 16, 16);
    }
    console_puts("\nStack trace\n");
    dump_stack_trace(sp);
    abort();
}

void abend(const char *msg)
{
    console_puts("ABEND: ");
    console_puts(msg);
    console_puts("\n");
    abort();
}
