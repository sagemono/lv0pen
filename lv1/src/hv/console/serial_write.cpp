#include "ux_runtime.h"

u32 g_serial_lock;
u32 g_serial_init;
u8 g_serial_ready;

#define UART(off) (*(volatile u32 *)(0x24000FFF300UL + (off)))
#define UART_DLL        UART(0x00)
#define UART_DLM        UART(0x04)
#define UART_LSR        UART(0x08)
#define UART_LCR        UART(0x10)
#define UART_FCR        UART(0x14)
#define UART_MCR        UART(0x18)
#define UART_THR        UART(0x1C)

static inline u32 compare_and_swap(volatile u32 *p, u32 old, u32 val)
{
    u32 prev;
    __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\t"
                     "stwcx. %3,0,%1\n\tbne- 1b\n2:"
                     : "=&r"(prev) : "r"(p), "r"(old), "r"(val) : "cr0", "memory");
    return prev;
}

static inline u32 exchange(volatile u32 *p, u32 val)
{
    u32 prev;
    __asm__ volatile("1: lwarx %0,0,%1\n\tstwcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(prev) : "r"(p), "r"(val) : "cr0", "memory");
    return prev;
}

static inline u64 mfmsr()
{
    u64 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    return msr;
}

static inline void mtmsrd_ee(u64 msr)
{
    __asm__ volatile("mtmsrd %0,1" : : "r"(msr) : "memory");
}

void serial_write(const char *buf, unsigned int len)
{
    volatile u32 *init = &g_serial_init;
    u32 state = compare_and_swap(init, 0, 1);
    switch (state) {
    case 0:
        __asm__ volatile("isync" ::: "memory");
        *(volatile u32 *)&g_serial_lock = 0;
        __asm__ volatile("lwsync" ::: "memory");
        UART_LCR = 0x808F;
        UART_LCR = 0x8E;
        UART_DLL = 0x4020;
        UART_DLM = 0;
        g_serial_ready = 1;
        UART_FCR = 2;
        UART_MCR = 23;
        *init = 2;
        break;
    case 1:
        __asm__ volatile("or 1,1,1");
        while (*init != 2)
            ;
        __asm__ volatile("or 2,2,2");
        __asm__ volatile("isync" ::: "memory");
        break;
    default:
        __asm__ volatile("isync" ::: "memory");
        break;
    }
    if (__builtin_expect(!*(volatile u8 *)&g_serial_ready, 0))
        return;

    volatile u32 *lock = &g_serial_lock;
    u64 msr = mfmsr();
    for (;;) {
        mtmsrd_ee(1);
        if (__builtin_expect(exchange(lock, 1) == 0, 1))
            break;
        mtmsrd_ee(msr);
        __asm__ volatile("or 1,1,1");
        while (__builtin_expect(*lock != 0, 0))
            ;
        __asm__ volatile("or 2,2,2");
    }
    const char *p = buf;
    for (int i = 0; i != (int)len; i++, p++) {
        while (!(UART_LSR & 0x100))
            ;
        char c = *p;
        if (c != 0) {
            UART_THR = c;
            if (c == '\n')
                UART_THR = '\r';
        }
    }
    __asm__ volatile("lwsync" ::: "memory");
    *lock = 0;
    mtmsrd_ee(msr);
}
