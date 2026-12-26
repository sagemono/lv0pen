#include "ux_fs.h"
#include "ux_fs_core.h"
#include "cellos_std.h"

class proc_dir : public fs_dir {
public:
    proc_dir(const char *name, u64 io_max) __attribute__((used));
    virtual ~proc_dir();

    fs_dir *m_partitions;
};

proc_dir::proc_dir(const char *name, u64 io_max)
    : fs_dir(name, io_max, 257)
{
    m_partitions = 0;
    m_partitions = new (std::nothrow) fs_dir("partitions", 0, 1);
    int rc;
    if (m_partitions == 0) {
        rc = 13;
    } else {
        rc = fs_node_status(m_partitions);
        if (rc != 0) {
            m_error = rc;
            return;
        }
        fs_dir *self = this;
        rc = self->add(m_partitions);
    }
    m_error = rc;
}

proc_dir::~proc_dir()
{
}
