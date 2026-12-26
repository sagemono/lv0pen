#include "iosys_sb_flash.h"
#include "encdec_device.h"
#include "console.h"
#include "cellos_std.h"

extern encdec_device *g_encdec_device;

static inline u64 next_device_id(storage_manager *m)
{
    spin_lock::guard g(&m->m_devices_lock);
    return ++*(volatile s64 *)&m->m_vflash_id;
}

void sub_287A54();

void sub_287A54()
{
    u64 id = next_device_id(g_storage_manager);
    g_encdec_device = new (std::nothrow) encdec_device(g_storage_manager, id);
    int rc = g_encdec_device->activate();
    if (g_encdec_device != 0) {
        if (rc == 0)
            return;
        delete g_encdec_device;
    }
    g_encdec_device = 0;
    console_puts("ERROR:: ENCDEC insufficint memory. driver not created\n");
}
