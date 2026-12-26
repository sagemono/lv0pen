#define CONSOLE_DEVICE_IMPL
#include "console_devices.h"

void copy_to_io(u64 dst, u64 src, u64 n);

class dbgcard_bridge {
public:
    u64 poll();
};

struct cp_message {
    u16 w0;
    u16 id;
    u32 w4;
    u64 tag;
};
struct cp_header {
    unsigned char b0, b1;
    u16 status;
    u32 len;
    unsigned char m, h, z, f;
    u32 ctl;
};

template <class T> static inline T bswap(T x)
{
    T out;
    unsigned char *dst = (unsigned char *)&out;
    unsigned char *src = (unsigned char *)&x + sizeof(T) - 1;
    for (unsigned int i = sizeof(T); i != 0; i--)
        *dst++ = *src--;
    return out;
}

void dbgcard4_device::v9()
{
}

int dbgcard4_device::receive(void *buf, u64 size, u16 *len)
{
    *len = 0;
    return 0;
}

dbgcard4_device::~dbgcard4_device()
{
    write_bar1(0x20, 4);
    write_ch(8, 1);
}

dbgcard4_device::dbgcard4_device(console_port *p, int a, pci_device *d, int bus, int b)
    : dbgcard_device(p, a, d, bus, b)
{
    write_bar1(0x20, 1);
    write_ch(8, 1);
    while (read_bar1(0x20) == 1)
        delay(10);
}

int dbgcard4_device::send(const void *buf, u64 len, u16 *status)
{
    *status = 0;
    rw_spin_lock::writer_lock w(&m_lock);
    const cp_message *frame = (const cp_message *)buf;
    cp_header header;
    u32 id_word[2];
    int rc = -9;
    if ((read_bar1(0x10) & 0xC0000000) == 0) {
        *status = len;
        u16 chan_id = bswap(frame->id);
        u16 tag = bswap(frame->tag);
        len -= 16;
        u16 n = len;
        *status += 16;
        u32 hlen = n + 24;
        header.b0 = 0x30;
        header.b1 = 0x10;
        header.status = 0;
        header.len = hlen;
        header.m = 'M';
        header.h = 'H';
        header.z = 0;
        header.f = 0x80;
        header.ctl = 0x00800300;
        id_word[0] = 0;
        id_word[1] = ((u32)tag << 16) | chan_id;
        const char *src = (const char *)buf + 16;
        u64 tx = m_tx_buf;
        if (m_cp_bridge != 0) {
            tx += m_cp_bridge->poll();
            copy_to_io(tx, (u64)&header, 16);
            copy_to_io(tx + 16, (u64)id_word, 8);
            copy_to_io(tx + 24, (u64)src, n);
        } else {
            __builtin_memcpy((void *)tx, &header, sizeof header);
            __builtin_memcpy((void *)(tx + 16), id_word, sizeof id_word);
            memcpy_stub((void *)(tx + 24), src, n);
        }
        __asm__ volatile("sync" ::: "memory");
        write_bar1(0x1C, hlen & 0x1FFFF);
        write_bar0(0x1C0, 1UL << m_channel);
        for (;;) {
            if ((read_bar0(0x18C) & (u32)(1UL << m_channel)) != 0)
                break;
            delay(10);
        }
        write_bar0(0x18C, 1UL << m_channel);
        rc = 0;
    }
    return rc;
}
