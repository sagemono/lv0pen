#include "pmpi.h"
#include "ux_fs.h"
#include "ux_resource.h"
#include "ux_event_handler.h"

extern u64 g_iosys_unit_count;
namespace {
struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};
iosys_unit s_iosys_unit;
}

int pmpi_set_thread_mode(pmpi_frame *f)
{
    set_thread_mode_kernel(0);
    return 0;
}

int pmpi_context_state(pmpi_frame *f)
{
    f->gpr[3] = context_state_kernel();
    return 0;
}

int pmpi_system_reboot(pmpi_frame *f)
{
    kernel_system_reboot();
    return 0;
}

int pmpi_construct_event_handler(pmpi_frame *f)
{
    long sig = f->gpr[3];
    ux_event_handler *h = new (std::nothrow) ux_event_handler(sig, 0);
    int rc = irq_thread_status(h);
    if (rc == 0) {
        u64 outlet = h->m_outlet;
        ux_object_resource *r = new (std::nothrow) ux_object_resource(outlet,
                                                                      (ux_list_node *)h);
        rc = ux_resource_status(r);
    }
    if (rc != 0) {
        if (rc == 13) {
            f->gpr[3] = -2;
            return -2;
        }
        f->gpr[3] = -32768;
        return -32768;
    }
    f->gpr[3] = 0;
    f->gpr[4] = h->m_outlet;
    return 0;
}
