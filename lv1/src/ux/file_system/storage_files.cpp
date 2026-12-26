#include "ux_storage_region.h"
#include "ux_fat_fs.h"
#include "loader_param.h"

u64 kernel_storage_manager_create();

class storage_device_a : public storage_device {
public:
    storage_device_a(u64 bus_type, u64 type, u64 port, u64 unit);
    char m_rest[216 - sizeof(storage_device)];
};
class storage_device_b : public storage_device {
public:
    storage_device_b(u64 bus_type, u64 type, u64 port, u64 unit);
    char m_rest[216 - sizeof(storage_device)];
};
class storage_device_c : public storage_device {
public:
    storage_device_c(u64 bus_type, u64 type, u64 port, u64 unit);
    char m_rest[216 - sizeof(storage_device)];
};
class storage_status_file : public fs_node {
public:
    storage_status_file(const char *name, u64 status);
    char m_rest[872 - sizeof(fs_node)];
};
class storage_region_file : public fs_node {
public:
    storage_region_file(const char *name, storage_region *r, u64 flags);
    char m_rest[968 - sizeof(fs_node)];
};
class storage_ioctl_file : public fs_node {
public:
    storage_ioctl_file(const char *name, storage_device *d);
    char m_rest[960 - sizeof(fs_node)];
};
class storage_detector_file : public fs_node {
public:
    storage_detector_file(const char *name);
    char m_rest[1064 - sizeof(fs_node)];
};

extern const u64 g_nand_ext_unit;
extern const u64 g_nor_unit;

extern interrupt_service_storage *g_storage_service_ready;
interrupt_service_storage *g_storage_service;
fs_node *g_storage_root;
fs_dir *g_storage_dev;
storage_device *g_flash;
storage_device *g_nor_flash;
storage_region *g_flash_region;
storage_region *g_nor_region;
storage_region *g_flash_lx;

__attribute__((used)) inline int flash_boot_is_nand(u64 boot)
{
    return boot - 256 > 255;
}

void add_device_file(u64 type, const char *name, u64 unit)
{
    storage_device_c *d = new (std::nothrow) storage_device_c(5, type, 0, unit);
    storage_ioctl_file *f = new (std::nothrow) storage_ioctl_file(name, d);
    g_storage_dev->add(f);
}

__attribute__((used)) inline void add_fat_volume(storage_device *d, u64 region, const char *name,
                                                 u64 flags)
{
    storage_region *r = new (std::nothrow) storage_region(d, region);
    fat_fs *fs = new (std::nothrow) fat_fs(r, name, flags);
    (void)fs;
}

__attribute__((used)) inline void add_region_file(storage_region *r, const char *name, u64 flags)
{
    storage_region_file *f = new (std::nothrow) storage_region_file(name, r, flags);
    g_storage_dev->add(f);
}

void storage_files_init()
{
    kernel_storage_manager_create();
    fs_node *root = (fs_node *)fs_core::instance()->m_root;
    g_storage_root = root;
    fs_node *dev = 0;
    ((fs_dir *)root)->lookup("dev", &dev, 0);
    g_storage_dev = (fs_dir *)dev;
    storage_status_file *s = new (std::nothrow) storage_status_file("flash_num", 1);
    g_storage_dev->add(s);
    if (g_storage_service_ready == 0)
        g_storage_service = new (std::nothrow) interrupt_service_storage;
    storage_detector_file *sd = new (std::nothrow) storage_detector_file("sd_detector");
    g_storage_dev->add(sd);

    u64 boot = 0;
    loader_param_get(loader_params(), "sys.flash.boot", &boot);
    u64 ext = 255;
    loader_param_get(loader_params(), "sys.flash.ext", &ext);
    ext &= 1;

    if (!flash_boot_is_nand(boot)) {
        g_nor_flash = new (std::nothrow) storage_device_b(5, 254, 0, g_nor_unit);
        g_nor_region = new (std::nothrow) storage_region(g_nor_flash, 0);
        add_region_file(g_nor_region, "rflash1", 0);
        add_region_file(g_nor_region, "eflash1", 4);
        g_flash = new (std::nothrow) storage_device_a(5, 14, 0, 0x20000);
        g_flash_region = new (std::nothrow) storage_region(g_flash, 0);
        add_region_file(g_flash_region, "rflash0", 0);
        add_region_file(g_flash_region, "eflash0", 4);
    } else if (ext == 0) {
        g_nor_flash = new (std::nothrow) storage_device_b(5, 254, 0, g_nor_unit);
        g_nor_region = new (std::nothrow) storage_region(g_nor_flash, 0);
        add_region_file(g_nor_region, "rflash0", 0);
        add_region_file(g_nor_region, "eflash0", 4);
        g_flash = new (std::nothrow) storage_device_a(5, 14, 0, 0x20000);
        g_flash_region = new (std::nothrow) storage_region(g_flash, 0);
        add_region_file(g_flash_region, "rvflash0", 0);
        add_region_file(g_flash_region, "evflash0", 4);
    } else {
        g_flash = new (std::nothrow) storage_device_a(5, 14, 0, g_nand_ext_unit);
        g_flash_region = new (std::nothrow) storage_region(g_flash, 0);
        add_region_file(g_flash_region, "rflash0", 0);
        add_region_file(g_flash_region, "eflash0", 4);
    }

    g_flash_lx = new (std::nothrow) storage_region(g_flash, 5);
    add_region_file(g_flash_lx, "rflash_lx", 0);
    add_region_file(g_flash_lx, "rflash_lxp", 32);
    add_fat_volume(g_flash, 2, "local_sys0", 0);
    add_device_file(5, "rbd0", 0x9000);
    add_device_file(255, "encdec0", 4096);
}
