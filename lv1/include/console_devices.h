#ifndef LV1_CONSOLE_DEVICES_H
#define LV1_CONSOLE_DEVICES_H

#include "logical_console.h"
#include "iosys_ioif.h"

#define DBGCARD_VENDOR  0x104D
#define DBGCARD_DEVICE  0x81FF

struct pci_device;
struct pci_devparam {
    u64 cfg_base;
    unsigned char bus;
    unsigned char dev;
    unsigned char fn;
    unsigned char pad;
    u16 vendor;
    u16 device;
#ifdef CONSOLE_DEVICE_IMPL
    pci_devparam() : cfg_base(0x4000000), bus(0), dev(0), fn(0), pad(0), vendor(0), device(0) { }
#endif
#ifdef PCI_DEVPARAM_MEMBERWISE_COPY
    pci_devparam(const pci_devparam &o)
        : cfg_base(o.cfg_base), bus(o.bus), dev(o.dev), fn(o.fn), pad(o.pad), vendor(o.vendor),
          device(o.device) { }
#endif
};
void pci_config_write32(pci_devparam *d, u64 reg, u32 v);
u32 pci_config_read32(pci_devparam *d, u64 reg);

class console_pci_bus {
public:
    pci_device *m_devices[32];
    int m_count;
    int m_index;

    int count(u16 vendor, u16 device);
    int find(int vendor, int device, int n, pci_device **out);
#ifdef CONSOLE_DEVICE_IMPL
    console_pci_bus(u64 index);
    int scan();
#endif
};

#ifdef CONSOLE_DEVICE_IMPL
class southbridge {
public:
    virtual ~southbridge();
    virtual void write32(u64 off, u32 v);
    virtual u32 read32(u64 off);
};
extern southbridge *g_southbridges[];
#endif
console_pci_bus *get_pci_bus(u64 index);

class dbgcard_setup_base {
public:
    dbgcard_setup_base();
};
class dbgcard_setup : public dbgcard_setup_base {
public:
    char pad[32];
    dbgcard_setup(int n);
};

class dbgcard_device : public console_device {
public:
    dbgcard_device(console_port *p, int a, pci_device *d, int bus, int b);
#ifdef CONSOLE_DEVICE_IMPL
    u32 m_bar0;
    u32 m_bar0_size;
    u32 m_bar1;
    u32 m_bar1_size;
    u64 m_tx_buf;
    u64 m_rx_buf;
    u32 m_status_buf;
    u32 m_channel;
    pci_devparam *m_devparam;
    class dbgcard_bridge *m_cp_bridge;
    bool m_rx_ready;

    ~dbgcard_device();
    int receive(void *buf, u64 size, u16 *len);
    int send(const void *buf, u64 len, u16 *status);
    int init();
    int v5();
    int v6();
    int v7();

    int irq();
    u64 region_size();
    u64 page_size();
    u64 window_size(u64 id);
    u64 window_address(u64 id);
    u64 window_offset(u64 id);
    u64 channel_bar1_address(u64 id);
    u64 channel_block_address(u64 id);
    u32 read_bar0(u32 off);
    void write_bar0(u32 off, u32 v);
    u32 read_bar1(u32 off);
    void write_bar1(u32 off, u32 v);
    void write_ch(u32 off, u32 v);
    u64 window_size2(u64 id);
    void irq_enable_188(u64 bit, int lock);
    void irq_disable_188(u64 bit, int lock);
    void tx_irq_enable(u64 bit, int lock);
    void rx_irq_enable(u64 bit, int lock);
    void rx_irq_done(u64 bit, int lock);
    void tx_irq_done(u64 bit, int lock);
    void setup();
    u32 cfg_read32(u32 reg);
    void cfg_write32(u32 reg, u32 v);
#endif
};
#ifdef CONSOLE_DEVICE_IMPL
class dbgcard4_device : public dbgcard_device {
public:
    dbgcard4_device(console_port *p, int a, pci_device *d, int bus, int b);
    ~dbgcard4_device();
    int receive(void *buf, u64 size, u16 *len);
    int send(const void *buf, u64 len, u16 *status);
    void v9();
};
#else
class dbgcard4_device : public console_device {
public:
    dbgcard4_device(console_port *p, int a, pci_device *d, int bus, int b);
};
#endif
class log_buffer;
class buffer_device : public console_device {
public:
    log_buffer *m_log;

    buffer_device(console_port *p, u64 size, char *buf);
#ifdef CONSOLE_DEVICE_IMPL
    ~buffer_device();
    int receive(void *buf, u64 size, u16 *len);
    int send(const void *buf, u64 len, u16 *status);
    int init();
    int v5();
    int v6();
    int v7();
    int poll(void *buf, u64 size, u16 *len);
    void v9();
#endif
};
class port8_device : public console_device {
public:
    port8_device(console_port *p, int arg);
#ifdef CONSOLE_DEVICE_IMPL
    ~port8_device();
    int receive(void *buf, u64 size, u16 *len);
    int send(const void *buf, u64 len, u16 *status);
    int init();
    int v5();
    int v6();
    int v7();
#endif
};

extern u64 g_hypervisor_console;
extern u64 g_hypervisor_console_request;
extern u64 g_console_packet_size;
int copy_console_port(u64 from, u64 to);

void abend_memory_shortage() __attribute__((noreturn));

#endif
