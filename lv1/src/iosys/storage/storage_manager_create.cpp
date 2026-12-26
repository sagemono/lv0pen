#include "iosys_storage.h"
#include "cellos_std.h"

storage_manager *g_storage_manager;
extern u64 g_storage_manager_made;

int storage_manager_create()
{
    if (g_storage_manager_made != 1) {
        storage_manager *m = new (std::nothrow) storage_manager;
        g_storage_manager = m;
        m->init_encdec();
    }
    g_storage_manager->repository_ready();
    return 0;
}
