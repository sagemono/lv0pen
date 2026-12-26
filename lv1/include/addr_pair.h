#ifndef LV1_ADDR_PAIR_H
#define LV1_ADDR_PAIR_H

#define ADDR_PAIR(a, b, sa, sb)                                         \
    __asm__ __volatile__("lis %0," #sa "@h\n\tlis %1," #sb "@h\n\t"     \
                         "ori %0,%0," #sa "@l\n\tori %1,%1," #sb "@l"   \
                         : "=&r"(a), "=r"(b))

#define ADDR_QUAD(a, b, c, d, sa, sb, sc, sd)                           \
    __asm__ __volatile__("lis %0," #sa "@h\n\tlis %1," #sb "@h\n\t"     \
                         "lis %2," #sc "@h\n\tlis %3," #sd "@h\n\t"     \
                         "ori %0,%0," #sa "@l\n\tori %1,%1," #sb "@l\n\t" \
                         "ori %2,%2," #sc "@l\n\tori %3,%3," #sd "@l"   \
                         : "=&r"(a), "=&r"(b), "=&r"(c), "=r"(d))

#endif
