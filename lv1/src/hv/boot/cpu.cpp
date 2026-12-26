#include "cpu.h"
#include "cellos_std.h"
#include "loader_param.h"
#include "spin_lock.h"
#include "once.h"

static const unsigned char large_page_shifts[] = { 24, 20, 16 };
static const unsigned char rm_size_shifts[] = { 38, 34, 30, 26, 28, 24, 23, 27 };

template <class T, class V> static inline const T *find(const T *p, const T *end, V v)
{
    for (; p != end; p++)
        if (*p == v)
            return p;
    return end;
}

static long s_tb_clk;

int l2_line_shift()
{
    return 7;
}

int icache_line_shift()
{
    return 7;
}

int dcache_line_shift()
{
    return 7;
}

__attribute__((used)) inline long tb_clk()
{
    if (s_tb_clk == 0) {
        u64 clk = 80;
        loader_param_get(loader_params(), "be.0.tb_clk", &clk);
        s_tb_clk = (long)clk / 100000;
    }
    return s_tb_clk;
}

static inline long timebase()
{
    long tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((unsigned int)tb == 0, 0));
    return tb;
}

long time_sec()
{
    long tb = timebase();
    return tb / (tb_clk() * 100000);
}

long time_msec()
{
    long tb = timebase();
    return tb / (tb_clk() * 100);
}

long time_usec()
{
    long tb = timebase();
    return tb * 10 / tb_clk();
}

__attribute__((used)) inline int max_large_page_sizes()
{
    return 2;
}

int virtual_address_bits()
{
    return 65;
}

int real_address_bits()
{
    return 42;
}

bool valid_large_page_sizes(int n, u64 shifts)
{
    if (n > max_large_page_sizes())
        return false;
    for (int i = 0; i < n; i++) {
        unsigned char shift = shifts >> (56 - 8 * i);
        if (find(large_page_shifts, large_page_shifts + 3, shift) == large_page_shifts + 3)
            return false;
    }
    return true;
}

bool valid_rm_size(u64 size)
{
    if (size == 0 || (size & -size) != size)
        return false;
    int shift = 63 - __builtin_clzl(size);
    for (const unsigned char *p = rm_size_shifts; p != rm_size_shifts + 8; p++)
        if (*p == shift)
            return true;
    return false;
}

bool valid_page_shift(int shift)
{
    if (shift == 12)
        return true;
    return find(large_page_shifts, large_page_shifts + 3, shift) != large_page_shifts + 3;
}

u64 rmls_encoding(u64 size)
{
    switch (63 - __builtin_clzl(size)) {
    case 23: return 0x18000000;
    case 24: return 0x14000000;
    case 26: return 0x0C000000;
    case 27: return 0x1C000000;
    case 28: return 0x10000000;
    case 30: return 0x08000000;
    case 34: return 0x04000000;
    default: return 0;
    }
}

inline spin_lock *hid_lock()
{
    static once<spin_lock> lock;
    return lock.get();
}

u64 modify_hid1(u64 value, u64 mask)
{
    spin_lock::guard g(hid_lock());
    u64 hid1;
    __asm__ volatile("mfspr %0,1009" : "=r"(hid1));
    value = (hid1 & ~mask) | (value & mask);
    if (value != hid1)
        __asm__ volatile("mtspr 1009,%0" : : "r"(value));
    return value;
}

void pulse_hid1()
{
    spin_lock::guard g(hid_lock());
    u64 hid1;
    __asm__ volatile("mfspr %0,1009" : "=r"(hid1));
    __asm__ volatile("mtspr 1009,%0" : : "r"(hid1 | 0x0200000000000000UL));
    __asm__ volatile("isync");
    __asm__ volatile("mtspr 1009,%0" : : "r"(hid1));
}

u64 modify_hid6(u64 value, u64 mask)
{
    spin_lock::guard g(hid_lock());
    u64 hid6;
    __asm__ volatile("mfspr %0,1017" : "=r"(hid6));
    value = (hid6 & ~mask) | (value & mask);
    if (value != hid6)
        __asm__ volatile("mtspr 1017,%0" : : "r"(value));
    return value;
}
