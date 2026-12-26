#include "ux_runtime.h"

void *memcpy_stub(void *d, const void *s, unsigned long n);
void *hv_fill(void *d, int c, unsigned long n);
unsigned long ux_strlen(const char *s);

void ux_nop()
{
}

int ux_strcmp(const char *a, const char *b)
{
    while (*a == *b++)
        if (*a++ == 0)
            return 0;
    return *(const unsigned char *)a - *(const unsigned char *)(b - 1);
}

void *ux_memcpy(void *d, const void *s, unsigned long n)
{
    return memcpy_stub(d, s, n);
}

void *ux_memset(void *d, int c, unsigned long n)
{
    return hv_fill(d, c, n);
}

char *ux_strncpy(char *dst, const char *src, unsigned long n)
{
    if (n != 0) {
        char *d = dst;
        const char *s = src;
        do {
            if ((*d++ = *s++) == 0) {
                while (--n != 0)
                    *d++ = 0;
                break;
            }
        } while (--n != 0);
    }
    return dst;
}

unsigned long ux_string_length(const char *s)
{
    return ux_strlen(s);
}
