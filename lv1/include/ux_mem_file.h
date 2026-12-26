#ifndef LV1_UX_MEM_FILE_H
#define LV1_UX_MEM_FILE_H

#include "ux_fs.h"

class mem_file : public fs_file {
public:
    mem_file(const char *name, u64 io_max, u64 device);
    virtual ~mem_file();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);
    virtual bool can_map();
    virtual int open();
    virtual int map(u64 offset, u64 size, int prot, int flags, u64 *vaddr);

    u64 m_device;
};

class dev_dir : public fs_dir {
public:
    dev_dir(const char *name, u64 io_max, u64 device);
    virtual ~dev_dir();

    u64 m_device;
};

#endif
