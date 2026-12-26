#ifndef LV1_CONSOLE_H
#define LV1_CONSOLE_H

typedef unsigned long u64;

extern "C" unsigned long strlen(const char *s);
extern "C" void abort() __attribute__((noreturn));

class log_buffer {
public:
    void init(u64 size, char *buf);
    void write(const char *buf, u64 len, u64 *written);

    char pad0[0x20];
    char *m_data;
    char pad28[0x38 - 0x28];
};

log_buffer *console_log();
void console_log_init(u64 size, char *buf);

class physical_console {
public:
    int write(const char *buf, u64 len);
};
physical_console *get_physical_console();

void serial_write(const char *buf, unsigned int len);
bool rsx_console_enabled();

class console_stream {
public:
    void set_base(int base);
};
extern console_stream g_console;
void put_long(long value);

void console_write(const char *buf, u64 len);

inline void put_char(char c);
void console_puts(const char *s);
void put_number(u64 value, int base, int width);

struct stack_frame {
    stack_frame *back;
    u64 cr;
    u64 lr;
};

void dump_stack_trace(stack_frame *sp);

void print_cpu_state();

void abend_assertion(const char *expr, const char *file, unsigned int line,
                     const char *function, stack_frame *sp, u64 *gprs)
    __attribute__((noreturn));
void abend(const char *msg) __attribute__((noreturn));

#endif
