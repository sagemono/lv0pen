#define CONSOLE_DEVICE_IMPL
#include "console_devices.h"

static inline u64 pci_make_config_address(pci_devparam *dp, u64 reg)
{
    unsigned char bus = dp->bus;
    u64 cfg_base = dp->cfg_base;
    bool z = (bus == 0);
    unsigned char flag = (z == 0);
    return (cfg_base & 0x0FD00000)
         | (u64)(flag << 24)
         | (bus << 16)
         | (u64)((dp->dev << 11) & 0x7F800)
         | (u64)(unsigned short)(dp->fn << 8)
         | (u64)(reg & 0xFD);
}

void pci_config_write32(pci_devparam *d, u64 reg, u32 v)
{
    southbridge *sb = g_southbridges[0];
    sb->write32(pci_make_config_address(d, reg), v);
}

u32 pci_config_read32(pci_devparam *d, u64 reg)
{
    southbridge *sb = g_southbridges[0];
    return sb->read32(pci_make_config_address(d, reg));
}
