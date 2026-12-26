#define IOSYS_MAIN_UNIT
#include "iosys_storage.h"
#include "iosys_ioif.h"
#include "io_irq.h"
#include "event_port.h"
#include "loader_param.h"
#include "console.h"
#include "net_port.h"

class shutdown_callback {
public:
    virtual ~shutdown_callback() { }
    virtual void invoke(u32 reason) = 0;
};
typedef callback_node<shutdown_callback> shutdown_callback_node;
extern lf_list g_shutdown_callbacks;

class shutdown_reason_function : public shutdown_callback {
public:
    void (*m_fn)(u32 reason);

    shutdown_reason_function(void (*fn)(u32)) : m_fn(fn) { }
    void invoke(u32 reason) { m_fn(reason); }
};

int sub_288544();
int network_init();

class sb_error_handler {
public:
    void start();
};
extern sb_error_handler *g_sb_error_handler;

extern u64 g_storage_manager_made;

template <class I> callback_node<I>::~callback_node()
{
    callback()->~I();
}

void iosys_partition_event(lpar *p, int event)
{
    u64 lpar = p->m_entry.m_id;
    if (event == 2) {
        g_storage_manager->close(lpar);
        g_storage_manager->broadcast(lpar);
    } else if (event == 3) {
        sb_dma_device::close_all(lpar);
        close_all_buses(lpar);
    } else if (event == 0) {
        g_net_state->shutdown();
    }
}

void iosys_shutdown(u32 reason)
{
    g_net_state->suspend(reason);
    g_storage_manager->stop_listeners(reason);
    storage_manager *m = g_storage_manager;
    if (m != 0)
        delete m;
    if (!(reason & 0x800))
        sb_dma_device::stop_clocks();
    get_ioif()->set_power(reason);
}

void iosys_main()
{
    loader_param_table *params = loader_params();
    int rc = sub_288544();
    if (rc != 0) {
        console_puts("iosys::bus::main() failed (");
        put_long(rc);
        console_puts(")\n");
    }
    rc = network_init();
    if (rc != 0) {
        console_puts("iosys::network::init() failed (");
        put_long(rc);
        console_puts(")\n");
    }
    rc = sb_dma_device::create();
    if (rc != 0) {
        console_puts("iosys::usb::init() failed (");
        put_long(rc);
        console_puts(")\n");
    }
    if ((u8)loader_param_get(params, "sys.lv1.iosys.storage", &g_storage_manager_made)
        && g_storage_manager_made == 1) {
        storage_manager *m = new (std::nothrow) storage_manager();
        g_storage_manager = m;
        m->init_encdec();
    }
    if (g_sb_error_handler != 0)
        g_sb_error_handler->start();
    new (sizeof(shutdown_reason_function))
        shutdown_callback_node(&g_shutdown_callbacks, (shutdown_reason_function *)0, iosys_shutdown);
    new (sizeof(partition_function))
        partition_callback_node(&g_partition_callbacks, (partition_function *)0, iosys_partition_event);
}
