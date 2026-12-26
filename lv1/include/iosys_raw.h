#ifndef LV1_IOSYS_RAW_H
#define LV1_IOSYS_RAW_H

typedef unsigned long u64;
typedef long s64;
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
typedef signed char s8;

#define LODWORD(x) (*((u32 *)&(x) + (sizeof(x) == 8 ? 1 : 0)))
#define HIDWORD(x) (*((u32 *)&(x)))
#define SLODWORD(x) (*((s32 *)&(x) + (sizeof(x) == 8 ? 1 : 0)))
#define LOWORD(x) (*((u16 *)&(x) + sizeof(x) / 2 - 1))
#define HIWORD(x) (*((u16 *)&(x)))
#define LOBYTE(x) (*((u8 *)&(x) + sizeof(x) - 1))
#define HIBYTE(x) (*((u8 *)&(x)))
#define BYTEn(x, n) (*((u8 *)&(x) + sizeof(x) - 1 - (n)))
#define BYTE1(x) BYTEn(x, 1)
#define BYTE2(x) BYTEn(x, 2)
#define BYTE3(x) BYTEn(x, 3)
#define BYTE4(x) BYTEn(x, 4)
#define BYTE5(x) BYTEn(x, 5)
#define BYTE6(x) BYTEn(x, 6)
#define WORDn(x, n) (*((u16 *)&(x) + sizeof(x) / 2 - 1 - (n)))
#define WORD1(x) WORDn(x, 1)
#define WORD2(x) WORDn(x, 2)

static inline u32 __ROL4__(u32 v, int n) { return (v << n) | (v >> (32 - n)); }
static inline u32 __ROR4__(u32 v, int n) { return (v >> n) | (v << (32 - n)); }
static inline u64 __ROL8__(u64 v, int n) { return (v << n) | (v >> (64 - n)); }
static inline u64 __ROR8__(u64 v, int n) { return (v >> n) | (v << (64 - n)); }
static inline s32 abs32(s32 v) { return v < 0 ? -v : v; }
static inline s64 abs64(s64 v) { return v < 0 ? -v : v; }
typedef int BOOL;

static inline u32 _byteswap_ulong(u32 v)
{
    return (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24);
}

static inline void __eieio() { __asm__ volatile("eieio" ::: "memory"); }
static inline void __lwsync() { __asm__ volatile("lwsync" ::: "memory"); }
static inline void __sync() { __asm__ volatile("sync" ::: "memory"); }
static inline u64 __mftb()
{
    u64 v;
    __asm__ volatile("mftb %0" : "=r"(v));
    return v;
}
static inline u64 __mfmsr()
{
    u64 v;
    __asm__ volatile("mfmsr %0" : "=r"(v));
    return v;
}
static inline void __mtmsrd(u64 v) { __asm__ volatile("mtmsrd %0,1" : : "r"(v) : "memory"); }
static inline u64 __mfpir()
{
    u64 v;
    __asm__ volatile("mfspr %0,1023" : "=r"(v));
    return v;
}

static inline u64 __spin_acquire(volatile u32 *w)
{
    u64 msr = __mfmsr();
    for (;;) {
        u32 old;
        __asm__ volatile("li 0,1\n\tmtmsrd 0,1\n1:\tlwarx %0,0,%1\n\tstwcx. 0,0,%1\n\tbne- 1b"
                         : "=&r"(old) : "r"(w) : "r0", "cr0", "memory");
        if (old == 0)
            return msr;
        __mtmsrd(msr);
        while (*w != 0)
            ;
    }
}
static inline void __spin_release(volatile u32 *w, u64 msr)
{
    __lwsync();
    *w = 0;
    __mtmsrd(msr);
}

template <class P, class V> static inline u32 __swap32(P p, V v)
{
    u32 old;
    __asm__ volatile("1:\tlwarx %0,0,%1\n\tstwcx. %2,0,%1\n\tbne- 1b"
                     : "=&r"(old) : "r"((u64)p), "r"((u64)v) : "cr0", "memory");
    return old;
}

#define SCC_ECMODE 0xF00
#define SCC_ECMODE_ALL_8BIT 0x00550155
#define SCC_MAEA 0xF50
#define SCC_MAEC 0xF54
#define SCC_CKCTRL 0xFF0
#define SCC_CKCTRL_CRST0 0x00010000
#define SCC_CKCTRL_CRST1 0x00020000
#define SCC_CKCTRL_CRST (SCC_CKCTRL_CRST0 | SCC_CKCTRL_CRST1)
#define SCC_CKCTRL_ATARESET 0x00040000
#define SCC_CKCTRL_OCLKEN 0x00000100
#define SCC_CKCTRL_LCLKEN 0x00000001

void sw_timer_init(void *timer, u64 deadline, void (*fn)(), void *arg);
bool timer_list_remove(void *list, void *timer);
void sw_timer_fini(void *timer);
void timer_list_add(void *list, void *timer);
void *sub_2BF304(long i);
struct loader_param_table;
loader_param_table *loader_params();
int loader_param_get(loader_param_table *t, const char *name, u64 *value);

#endif
