#ifndef LV1_LPM_SIGNAL_H
#define LV1_LPM_SIGNAL_H

#include "spin_lock.h"
#include "cellos_std.h"

struct __attribute__((packed, aligned(8))) lpm_signal_setting {
    u64 m_signal;
    u64 m_x08;
    u64 m_x10;
    u64 m_x18;
    u64 m_x20;
    u64 m_bit;
    u64 m_x30;
    unsigned char m_code;
    unsigned char m_value;

#ifdef __cplusplus
    lpm_signal_setting()
        : m_signal(0), m_x08(0), m_x10(0), m_x18(0), m_x20(0),
          m_bit(-1), m_x30(0), m_code(0), m_value(0) { }
#endif
};

static inline void lpm_mtspr_hid6(u64 v)
{
    __asm__ volatile("mtspr 1017,%0" : : "r"(v));
}

extern const u64 g_lpm_signal_nibble[4];

#define LPM_SIGNAL_REFUSED      0x2805ec8626314901UL
#define LPM_SIGNAL_BAD_UNIT     0x2805ec8626314902UL

class lpm_signal_group {
public:
    spin_lock m_lock;
    u32 m_attached;
    u64 m_group;
    u64 m_mmio_base;
    lpm_signal_setting m_setting;

    lpm_signal_group(u64 group, u64 mmio_base)
        : m_attached(0), m_group(group), m_mmio_base(mmio_base) { }

    virtual ~lpm_signal_group() { }

    volatile u64 &reg(u64 offset) { return *(volatile u64 *)(m_mmio_base + offset); }

    volatile u64 &spe_reg(u64 bit, u64 offset)
    { return *(volatile u64 *)(m_mmio_base + (bit << 13) + offset); }

#ifndef LPM_SIGNAL_DETACH_ATTR
#define LPM_SIGNAL_DETACH_ATTR
#endif
    void detach() LPM_SIGNAL_DETACH_ATTR
    {
        if (__builtin_expect(m_attached != 0, 1)
            && __builtin_expect(m_setting.m_signal != 0, 1)) {
            spin_lock::lock g(&m_lock);
            disable();
            m_attached = 0;
        }
    }

    u64 take(const lpm_signal_setting *s, unsigned char a, unsigned char b)
    {
        u64 mask = (unsigned short)s->m_signal;
        unsigned char code = 5, value = 0;
        bool found = false;
        if (__builtin_expect(mask != 0, 1)) {
            const u64 *p = g_lpm_signal_nibble;
            for (int i = 0; i < 4; i++) {
                u64 m = *p++;
                code = i;
                u64 hit = mask & m;
                u64 rest = mask & ~m;
                if (__builtin_expect(hit != 0, 0)) {
                    found = true;
                    value = (unsigned char)(hit >> (i * 4));
                    if (__builtin_expect(rest == 0, 0))
                        goto checked;
                    break;
                }
            }
            code = 6;
            value = 0;
            found = false;
        }
    checked:
        if (__builtin_expect(!found, 0)
            || __builtin_expect(code != a && code != b, 0))
            return LPM_SIGNAL_REFUSED;
        lpm_signal_setting *d = &m_setting;
        *d = *s;
        d->m_code = code;
        d->m_value = value;
        return 0;
    }

    u64 take_one(const lpm_signal_setting *s, unsigned char a)
    {
        u64 mask = (unsigned short)s->m_signal;
        unsigned char code = 5, value = 0;
        bool found = false;
        if (__builtin_expect(mask != 0, 1)) {
            const u64 *p = g_lpm_signal_nibble;
            for (int i = 0; i < 4; i++) {
                u64 m = *p++;
                code = i;
                u64 hit = mask & m;
                u64 rest = mask & ~m;
                if (__builtin_expect(hit != 0, 0)) {
                    found = true;
                    value = (unsigned char)(hit >> (i * 4));
                    if (__builtin_expect(rest == 0, 0))
                        goto checked;
                    break;
                }
            }
            code = 6;
            value = 0;
            found = false;
        }
    checked:
        if (__builtin_expect(!found, 0)
            || (__builtin_expect(code != a && code != 6, 0)
                && __builtin_expect(a != 6, 0)))
            return LPM_SIGNAL_REFUSED;
        lpm_signal_setting *d = &m_setting;
        *d = *s;
        d->m_code = code;
        d->m_value = value;
        return 0;
    }

    u64 take_any(const lpm_signal_setting *s)
    {
        u64 mask = (unsigned short)s->m_signal;
        unsigned char code = 5, value = 0;
        bool found = false;
        if (__builtin_expect(mask != 0, 1)) {
            const u64 *p = g_lpm_signal_nibble;
            for (int i = 0; i < 4; i++) {
                u64 m = *p++;
                code = i;
                u64 hit = mask & m;
                u64 rest = mask & ~m;
                if (__builtin_expect(hit != 0, 0)) {
                    found = true;
                    value = (unsigned char)(hit >> (i * 4));
                    if (__builtin_expect(rest == 0, 0))
                        goto checked;
                    break;
                }
            }
            code = 6;
            value = 0;
            found = false;
        }
    checked:
        if (__builtin_expect(!found, 0))
            return LPM_SIGNAL_REFUSED;
        lpm_signal_setting *d = &m_setting;
        *d = *s;
        d->m_code = code;
        d->m_value = value;
        return 0;
    }

    u64 take_whole(const lpm_signal_setting *s)
    {
        u64 mask = s->m_signal;
        u64 status = 0;
        unsigned char code;
        if ((mask & 0xf000) == 0xf000 && (mask & ~0xf000UL) == 0) {
            code = 3;
        } else {
            status = LPM_SIGNAL_REFUSED;
            code = 6;
        }
        if ((mask & 0xf0) == 0xf0 && (mask & ~0xf0UL) == 0) {
            status = 0;
            code = 1;
        }
        lpm_signal_setting *d = &m_setting;
        *d = *s;
        m_setting.m_code = code;
        return status;
    }

    virtual u64 set(const lpm_signal_setting *s);
    virtual void enable();
    virtual void disable();

    void attach();
    u64 try_set(const lpm_signal_setting *s);
};

lpm_signal_group *make_lpm_signal_group(u64 *status, u64 group, u64 mmio_base);

#endif
