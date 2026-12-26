#include "ux_mem_file.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

dev_dir::~dev_dir()
{
}

static inline int add_new(fs_dir *d, fs_node *n)
{
    if (n == 0)
        return 13;
    int rc = fs_node_status(n);
    if (rc != 0)
        return rc;
    return d->add(n);
}

dev_dir::dev_dir(const char *name, u64 io_max, u64 device)
    : fs_dir(name, io_max, 1025)
{
    m_device = device;
    mem_file *mem = new (std::nothrow) mem_file("mem", 0x4000000000000000UL, m_device);
    if (mem == 0) {
        m_error = 13;
        return;
    }
    add(mem);
    m_error = add_new(this, new (std::nothrow) fs_dir("vuart", 0, 1));
}
