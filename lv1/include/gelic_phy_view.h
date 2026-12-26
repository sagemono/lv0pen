#ifndef LV1_GELIC_PHY_VIEW_H
#define LV1_GELIC_PHY_VIEW_H

#include "gelic.h"

#ifndef GELIC_PHY_WINDOW
#define GELIC_PHY_WINDOW g_gelic_device
#endif

#define MDIO_READ_CMD(reg)      (0x200000 | (reg) << 16)
#define MDIO_WRITE_CMD(reg, v)  (0x200000 | (reg) << 16 | (v))

#define MDIO_READ_RAW(cmd, v) \
    do { \
        volatile u32 *r_ = (volatile u32 *)((GELIC_PHY_WINDOW->m_ea + 0x70) | 0x8000000000000000UL); \
        *r_ = (cmd); \
        for (int n_ = 1000; n_ != 0; n_--) \
            if ((int)*r_ >= 0) { \
                (v) = *r_; \
                break; \
            } \
    } while (0)
#define MDIO_READ(reg, v) MDIO_READ_RAW(MDIO_READ_CMD(reg), v)
#define MDIO_READ_SPLIT(reg, v) \
    do { \
        *(volatile u32 *)((GELIC_PHY_WINDOW->m_ea + 0x70) | 0x8000000000000000UL) = MDIO_READ_CMD(reg); \
        volatile u32 *r_ = (volatile u32 *)((GELIC_PHY_WINDOW->m_ea + 0x70) | 0x8000000000000000UL); \
        for (int n_ = 1000; n_ != 0; n_--) \
            if ((int)*r_ >= 0) { \
                (v) = *r_; \
                break; \
            } \
    } while (0)

static inline bool mdio_write(u32 cmd)
{
    u64 base = GELIC_PHY_WINDOW->m_ea;
    volatile u32 *st = (volatile u32 *)(base | 0x8000000000000000UL);
    *(volatile u32 *)((base + 0x6C) | 0x8000000000000000UL) = cmd;
    for (int n = 1000; n != 0; n--)
        if (*st & 0x80) {
            *st = 0x80;
            return true;
        }
    return false;
}

#endif
