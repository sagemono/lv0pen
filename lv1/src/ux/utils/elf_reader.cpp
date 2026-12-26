#define ELF_READER_UNIT
#include "ux_elf.h"

elf_reader::~elf_reader()
{
}

int elf_reader::is_valid()
{
    if (m_ehdr.e_ident[0] == 0x7F && m_ehdr.e_ident[1] == 'E' && m_ehdr.e_ident[2] == 'L'
        && m_ehdr.e_ident[3] == 'F' && m_ehdr.e_ident[4] == 2 && m_ehdr.e_ident[5] == 2
        && m_ehdr.e_ident[6] == 1
        && (m_ehdr.e_ident[7] == 0 || m_ehdr.e_ident[7] == 0x66)
        && m_ehdr.e_ident[8] == 0 && m_ehdr.e_machine == 21)
        return (u32)__builtin_clz(m_ehdr.e_version ^ 1) >> 5;
    return 0;
}

elf_reader::elf_reader(fs_file *f)
{
    m_file = f;
    f->pread(&m_ehdr, 0, sizeof m_ehdr);
}

bool elf_reader::get_phdr(unsigned int i, elf64_phdr *ph)
{
    if (i >= m_ehdr.e_phnum)
        return 0;
    m_file->pread(ph, m_ehdr.e_phoff + (u32)(i * m_ehdr.e_phentsize), sizeof *ph);
    return 1;
}

elf_reader::elf_reader(const elf_reader &o)
{
    m_file = o.m_file;
    ux_memcpy(&m_ehdr, &o.m_ehdr, sizeof m_ehdr);
}
