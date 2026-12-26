#include "gelic.h"
#include "iosys_ioif.h"

iosys_mapped_region *g_gelic_device;
iosys_mapped_region *g_gelic_device2;

u64 gelic_mac_hash(u64 mac)
{
    unsigned char bytes[6];
    int crc = -1;
    long i;
    for (i = 0; ; ) {
        unsigned char b = mac;
        unsigned short r = 0;
        for (int k = 0; k < 8; k++) {
            r <<= 1;
            r |= b & 1;
            b >>= 1;
        }
        bytes[i] = r;
        if (++i == 6)
            break;
        mac >>= 8;
    }
    for (i = 0; i < 6; i++) {
        crc ^= bytes[i] << 24;
        for (int k = 0; k < 8; k++) {
            if (crc < 0)
                crc = (crc << 1) ^ 0x04C11DB7;
            else
                crc <<= 1;
        }
    }
    return (unsigned char)((((u32)crc >> 24) & 0xF8) | (crc & 7));
}

static inline bool is_expected(u32 e, u32 v) { return e == v; }

int gelic_write_and_wait(u64 off, u32 value, const u32 *expect, unsigned int n, long delay)
{
    gelic_reg(off) = value;
    int tries = 0;
    do {
        u32 v = gelic_reg(off);
        for (unsigned int i = 0; i < n; i++)
            if (is_expected(expect[i], v))
                return 0;
        iosys_udelay(delay);
    } while (__builtin_expect(tries++ != 999, 1));
    return (int)0xFFFF8000;
}

int gelic_find_devices()
{
    int r = get_ioif()->device(0)->map_mmio_slot_locked(1, &g_gelic_device, 0);
    if (r != 0)
        return r;
    return get_ioif()->device(0)->map_mmio_slot_locked(0, &g_gelic_device2, 0);
}
