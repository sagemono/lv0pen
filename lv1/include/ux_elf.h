#ifndef LV1_UX_ELF_H
#define LV1_UX_ELF_H

#include "ux_fs.h"

struct elf64_ehdr {
    u8 e_ident[16];
    u16 e_type;
    u16 e_machine;
    u32 e_version;
    u64 e_entry;
    u64 e_phoff;
    u64 e_shoff;
    u32 e_flags;
    u16 e_ehsize;
    u16 e_phentsize;
    u16 e_phnum;
    u16 e_shentsize;
    u16 e_shnum;
    u16 e_shstrndx;
};

struct elf64_phdr {
    u32 p_type;
    u32 p_flags;
    u64 p_offset;
    u64 p_vaddr;
    u64 p_paddr;
    u64 p_filesz;
    u64 p_memsz;
    u64 p_align;
};

class elf_reader {
public:
    elf_reader(fs_file *f);
    elf_reader(const elf_reader &o);
    ~elf_reader();
#ifdef ELF_READER_UNIT
    int is_valid();
#else
    bool is_valid();
#endif
    bool get_phdr(unsigned int i, elf64_phdr *ph);

    fs_file *m_file;
    elf64_ehdr m_ehdr;
};

class fs_proxy : public fs_file {
public:
    fs_proxy(fs_file *target);
    virtual ~fs_proxy();
    virtual int get_type();
    virtual u32 get_owner();
    virtual int open();
    virtual int close(bool *destroy);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int map(u64 offset, u64 len, int prot, int flags, u64 *vaddr);
    virtual bool readable();
    virtual bool writable();
    virtual bool has_exception();
    virtual int wait(select_waiter *w, int kind);
    virtual void wake(int kind);
    virtual void pread(void *buf, u64 offset, u64 size);
    virtual int validate() = 0;

    fs_file *m_target;
};

class elf_file : public fs_proxy {
public:
    elf_file(fs_file *target);
    elf_file(const elf_file &o);
    virtual ~elf_file();
    virtual int validate();
    virtual u64 get_auth_id();

    elf_reader *m_elf;
};

elf_file *open_executable(fs_file *f);

#endif
