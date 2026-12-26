#include "ux_runtime.h"

int dcache_line_shift();
void console_port0_poll();

template <class T>
static inline const T &min_of(const T &a, const T &b)
{
    return b < a ? b : a;
}

extern "C" void abort()
{
    console_port0_poll();
    unsigned long hid0;
    __asm__ volatile("mfspr %0,1008" : "=r"(hid0));
    hid0 |= 1UL << 32;
    __asm__ volatile("lwsync\n\tmtspr 1008,%0\n\tlwsync\n\tisync\n\tattn" : : "r"(hid0) : "memory");
    for (;;)
        ;
}

extern "C" unsigned long strlen(const char *s)
{
    unsigned long n = 0;
    while (s[n] != 0)
        n++;
    return n;
}

extern "C" void *memset(void *d, int c, unsigned long n)
{
    int shift = dcache_line_shift();
    unsigned char *p = (unsigned char *)d;
    if ((unsigned char)c == 0 && n > 15) {
        unsigned long k = min_of(n, -(unsigned long)p & 7);
        for (unsigned long i = 0; i < k; i++)
            *p++ = 0;
        n -= k;
        if (n == 0)
            return d;
        unsigned long line = 1UL << shift;
        unsigned long words = min_of(n, -(unsigned long)p & (line - 1)) >> 3;
        for (unsigned long i = 0; i < words; i++, p += 8)
            *(unsigned long *)p = 0;
        n -= words << 3;
        if (n == 0)
            return d;
        unsigned long lines = n / line;
        for (unsigned long i = 0; i < lines; i++, p += line)
            __asm__ volatile("dcbz 0,%0" : : "r"(p) : "memory");
        n %= line;
        words = n >> 3;
        for (unsigned long i = 0; i < words; i++, p += 8)
            *(unsigned long *)p = 0;
        n &= 7;
    }
    for (unsigned long i = n; i != 0; i--)
        *p++ = c;
    return d;
}
