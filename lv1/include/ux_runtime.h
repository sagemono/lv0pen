#ifndef LV1_UX_RUNTIME_H
#define LV1_UX_RUNTIME_H

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef long s64;
typedef int s32;

int ux_printf(const char *fmt, ...);

void *ux_memcpy(void *d, const void *s, unsigned long n);
void *ux_memset(void *d, int c, unsigned long n);
unsigned long ux_string_length(const char *s);
char *ux_strncpy(char *d, const char *s, unsigned long n);
char *ux_strnchr(const char *s, int c, int n);

#define UX_LOG(kind, file, line, ...) \
    (ux_printf("%s(%d)\n" kind "> ", file, line), ux_printf(__VA_ARGS__))
#define UX_ERROR(file, line, ...) UX_LOG("ERROR", file, line, __VA_ARGS__)
#define UX_FATAL(file, line, ...) UX_LOG("FATAL", file, line, __VA_ARGS__)
#define UX_INFO(file, line, ...) UX_LOG("_INFO", file, line, __VA_ARGS__)

class core_status {
public:
    core_status(int code, long info);
    virtual ~core_status();
    void set_code(int code);
    u32 code();

    int m_code;
    long m_info;
};

int host_file_type(u64 dev, u64 file);
#ifdef HOST_WRITE_U64_LEN
int host_write(u64 dev, u64 file, u64 offset, u64 len, u64 buf);
#else
int host_write(u64 dev, u64 file, u64 offset, int len, u64 buf);
#endif
int host_read(u64 dev, u64 file, u64 offset, u64 len, u64 buf);
u64 host_file_size(u64 dev, u64 file);

u64 get_timebase();

#endif
