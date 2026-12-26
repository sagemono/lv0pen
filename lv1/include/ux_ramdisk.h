#ifndef LV1_UX_RAMDISK_H
#define LV1_UX_RAMDISK_H

#include "ux_fs.h"

int release_ramdisk();

class ramdisk_dir : public fs_dir {
public:
    ramdisk_dir(const char *name, u64 io_max) __attribute__((used));
    virtual ~ramdisk_dir();
    virtual int get_type();
};

class ramdisk_file : public fs_file {
public:
    ramdisk_file(const char *name, u64 io_max, int *owner) __attribute__((used));
    virtual ~ramdisk_file();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);

    char *data() { return (char *)m_owner; }
};

#endif
