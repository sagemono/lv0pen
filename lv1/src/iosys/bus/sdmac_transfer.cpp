#define VALID_IO_PAGE_SHIFT_BOOL
#define SDMAC_TRANSFER_UNIT
#include "iosys_sb_epcic.h"
#include "console.h"

#define put_hex(msg, v)                 \
    do {                                \
        console_puts(msg);              \
        g_console.set_base(16);         \
        put_long(v);                    \
        console_puts("\n");             \
    } while (0)

bool sdmac_check_transfer(xdr_segment *xdr, u32 ddr, u32 size, u64 shift)
{
    if (!valid_io_page_shift(shift)) {
        put_hex("io_page_size is wrong. 0x", shift);
        return false;
    }
    u64 page = io_page_size(shift);
    if (ddr % page != 0) {
        put_hex("ddr_address alignment is wrong. 0x", ddr);
        return false;
    }
    if (size % page != 0) {
        put_hex("ddr_size is wrong. 0x", size);
        return false;
    }
    u64 total = 0;
    for (xdr_segment *s = xdr; s != 0; s = s->next) {
        if (s->addr % page != 0) {
            put_hex("xdr_address alignment is wrong. 0x", s->addr);
            return false;
        }
        total += s->size;
        if (s->size % page != 0) {
            put_hex("xdr_size is wrong. 0x", s->size);
            return false;
        }
    }
    if (size != total) {
        console_puts("xdr size is not same as ddr_size.\n");
        console_puts(" xdr_size : 0x");
        g_console.set_base(16);
        put_long(total);
        console_puts("\n");
        console_puts(" ddr_size : 0x");
        g_console.set_base(16);
        put_long(size);
        console_puts("\n");
        return false;
    }
    return true;
}

int sdmac_transfer(xdr_segment *xdr, u32 ddr, u32 size, u64 shift, bool wait)
{
    int rc = -17;
    if (!sdmac_check_transfer(xdr, ddr, size, shift))
        return rc;
    if (get_ioif() == 0) {
        console_puts("SDMAC: can't get sb bus driver\n");
        return -32768;
    }
    sdmac *d = (sdmac *)get_ioif()->m_176;
    if (d == 0) {
        console_puts("SDMAC: can't get sdmac driver\n");
        return -32768;
    }
    ioif_device *dev = get_ioif()->device(11);
    if (dev == 0) {
        console_puts("SDMAC: can't get sdmac device\n");
        return -32768;
    }
    iosys_reserved_region *region;
    rc = dev->reserve_dma_locked(size, &region, shift, 0);
    if (rc != 0) {
        put_hex("SDMAC: can't reserve dma region. error:", rc);
        return rc;
    }
    u32 n = 0;
    u64 off = 0;
    iosys_mapped_region *map;
    for (xdr_segment *s = xdr; s != 0; s = s->next) {
        rc = dev->map_dma_locked(region, off, s->size, &s->addr, &map, 0xE000000000000000UL, 0);
        d->set_descriptor(n++, map->m_region->m_base + map->m_offset, ddr + off, s->size);
        off += s->size;
    }
    d->end_chain(n);
    d->start(1, wait);
    d->wait(n);
    for (map = region->nth(0); map != 0; ) {
        iosys_mapped_region *next = map->m_next;
        dev->unmap_dma_locked(map);
        map = next;
    }
    dev->release_dma_locked(region);
    return rc;
}

int sdmac_transfer_wait(xdr_segment *xdr, u32 ddr, u32 size, u64 shift)
{
    return sdmac_transfer(xdr, ddr, size, shift, true);
}
