#ifndef LV1_UX_CERTIFIED_FILE_H
#define LV1_UX_CERTIFIED_FILE_H

#include "ux_fs.h"

struct cf_header {
    u32 magic;
    u32 version;
    u16 key_revision;
    u16 category;
    u32 ext_header_size;
    u64 file_offset;
    u64 file_size;
};

class certified_file {
public:
    certified_file(fs_file *f);
    virtual ~certified_file();
    virtual int validate();

    u64 m_8;
    cf_header m_header;
    fs_file *m_file;
};

#endif
