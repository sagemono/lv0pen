#ifndef LV1_UX_FS_CORE_H
#define LV1_UX_FS_CORE_H

#include "ux_runtime.h"

class fs_node;

#ifndef FS_OBJECT_DTOR_ATTR
#define FS_OBJECT_DTOR_ATTR
#endif
class fs_object {
public:
    virtual ~fs_object() FS_OBJECT_DTOR_ATTR { }
};

class fs_core {
public:
    fs_core() __attribute__((used));

    static fs_core *instance();

    int namei(const char *path, fs_node **out, int flags);

    fs_node *m_root;
    fs_object m_head;
    fs_object *m_prev;
    fs_object *m_next;
};

bool fs_access(fs_node *n, int mode);

int fs_node_status(fs_node *n);

void *find_boot_image(u64 *size);
int mfs_mount(void *image, u64 size);
void storage_files_init();
int ux_file_system_start();

#endif
