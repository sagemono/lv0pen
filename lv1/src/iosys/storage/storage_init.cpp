#define STORAGE_INIT_UNIT
#include "iosys_sb_flash.h"
#include "iosys_patac.h"
#include "encdec_device.h"
#include "console.h"
#include "cellos_std.h"

extern encdec_device *g_encdec_device;

struct pata_bring_up {
    pata_port *m_port;
    hdd_device *m_hdd;
    bdvd_device *m_bdvd;
    u64 m_drive;
    u64 pad20;
    u64 m_port_index;
    u64 m_drives;
    u32 *m_state;
    void *m_device[2];
    u64 m_irq[2];
};

void sub_287E60(void *arg, int status);

static inline u64 next_device_id(storage_manager *m)
{
    spin_lock::guard g(&m->m_devices_lock);
    return ++*(volatile s64 *)&m->m_vflash_id;
}

long create_pata_port(u64 port, u32 *state, u64 *out)
{
    pata_bring_up *b = (pata_bring_up *)std::malloc(sizeof(pata_bring_up));
    b->m_state = state;
    b->m_port_index = port;
    b->m_drives = (u64)(port == 0) + 1;
    void **dev = b->m_device;
    u64 n = 0;
    do {
        void *p = std::malloc(8008);
        *dev++ = p;
        if (p == 0) {
            void **q = b->m_device;
            for (u64 i = 0; i != n; i++)
                std::free(*q++);
            return -2;
        }
        n++;
    } while (b->m_drives > n);

    pata_port *pp = new (std::nothrow) pata_port((u32)port, g_encdec_device);
    b->m_port = pp;
    b->m_drive = 0;
    if (pp == 0) {
        void **q = b->m_device;
        for (u64 i = 0; b->m_drives > i; i++)
            std::free(*q++);
        std::free(b);
        return -2;
    }

    iosys_device *bus = pp->m_patac->m_dev;
    if (b->m_drives != 0) {
        u64 *irq = b->m_irq;
        u64 i = 0;
        do {
            u64 ea = 0;
            iosys_mapped_region *r;
            int rc = bus->map_reserved(4096, &ea, &r, 12, 0xE000000000000000UL);
            g_encdec_device->map_reserved(4096, &ea, &r, 12, 0xE000000000000000UL);
            if (__builtin_expect(rc != 0, 0))
                abend("");
            i++;
            *irq++ = ea;
        } while (b->m_drives > i);
    }

    if (b->m_port->start(sub_287E60, b) != 0) {
        delete b->m_port;
        if (b->m_drives != 0) {
            void **q = b->m_device;
            u64 i = 0;
            do {
                i++;
                std::free(*q++);
            } while (b->m_drives > i);
        }
        std::free(b);
        return -32768;
    }
    *out = (u64)b->m_port;
    return 0;
}

void sub_287E60(void *arg, int)
{
    volatile pata_bring_up *b = (volatile pata_bring_up *)arg;
    if (b->m_drive >= b->m_drives) {
        *b->m_state = 1;
        return;
    }
    if (b->m_port_index == 1 && b->m_drive == 1) {
        *b->m_state = 1;
        return;
    }
    if (b->m_port_index == 0 && b->m_drive == 1 && b->m_port->device_type(0) == 2) {
        *b->m_state = 1;
        return;
    }
    (void)b->m_port_index;
    (void)b->m_drive;
    if (b->m_port->device_type((u8)b->m_drive) == 2) {
        u64 id = next_device_id(g_storage_manager);
        hdd_device *d = new ((void *)b->m_device[b->m_drive])
            hdd_device(g_storage_manager, id, b->m_port, g_encdec_device, b->m_drive, b->m_port_index == 0);
        b->m_hdd = d;
        if (b->m_hdd == 0)
            return;
        if (b->m_port_index != 0)
            b->m_hdd->connect_irq(b->m_irq[b->m_drive]);
        switch (g_storage_manager->m_flash_ext_a) {
        case 1:
            if (b->m_hdd->get_type() == 0 && b->m_hdd->get_port() == 2)
                b->m_hdd->create_vflash();
        }
        b->m_hdd->activate();
        if (b->m_hdd->start(229, sub_287E60, (void *)b) != 0)
            return;
    } else if (b->m_port->device_type((u8)b->m_drive) == 1) {
        u64 id = next_device_id(g_storage_manager);
        bdvd_device *d = new ((void *)b->m_device[b->m_drive])
            bdvd_device(g_storage_manager, id, b->m_port, g_encdec_device, b->m_drive);
        b->m_bdvd = d;
        if (b->m_bdvd == 0)
            return;
        b->m_bdvd->activate();
        if (b->m_bdvd->start(229, sub_287E60, (void *)b) != 0)
            return;
    } else {
        if (g_storage_manager->m_flash_ext_a == 1 && b->m_port_index == 1 && b->m_drive == 0)
            g_storage_manager->notify_all(14);
        return;
    }
    b->m_drive++;
}
