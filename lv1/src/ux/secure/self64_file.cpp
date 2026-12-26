#include "ux_certified_file.h"
#include "ux_elf.h"

#define SELF64_FILE "../../src/UX/selective/secure/self64_file.cc"

class self64_file : public certified_file, public elf_file {
public:
    self64_file(fs_file *src);
    virtual ~self64_file();
    virtual int validate();
    virtual u64 get_auth_id();
    virtual void pread(void *buf, u64 offset, u64 size);

    u64 m_3a8;
};

int self64_file::validate()
{
    int rc = certified_file::validate();
    if (rc != 0) {
        UX_ERROR(SELF64_FILE, 36, "self64_file: validation of certified_file failed (%d)\n", rc);
        return rc;
    }
    return elf_file::validate();
}

self64_file::~self64_file()
{
}

self64_file::self64_file(fs_file *src)
    : certified_file(src), elf_file(src)
{
}

u64 self64_file::get_auth_id()
{
    u64 info[4];
    u64 ext[10];
    elf_file *elf = this;
    elf->m_target->pread(ext, 32, 80);
    elf->m_target->pread(info, ext[1], 32);
    return info[0];
}

void self64_file::pread(void *buf, u64 offset, u64 size)
{
    m_target->pread(buf, offset + m_header.file_offset, size);
}

elf_file *open_executable(fs_file *f)
{
    int magic = f->get_owner();
    if (magic == 0x7F454C46)
        return new (std::nothrow) elf_file(f);
    if (magic == 0x53434500) {
        self64_file *s = new (std::nothrow) self64_file(f);
        if (s != 0)
            return s;
    }
    return 0;
}
