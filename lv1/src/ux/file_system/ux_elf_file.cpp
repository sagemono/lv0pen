#include "ux_elf.h"

u32 fs_proxy::get_owner()
{
    return m_target->get_owner();
}

int fs_proxy::open()
{
    return m_target->open();
}

int fs_proxy::close(bool *destroy)
{
    return m_target->close(destroy);
}

int fs_proxy::read(u64 addr, u64 size, u64 offset, u64 *done)
{
    return m_target->read(addr, size, offset, done);
}

int fs_proxy::write(u64 addr, u64 size, u64 offset, u64 *done)
{
    return m_target->write(addr, size, offset, done);
}

int fs_proxy::get_type()
{
    return m_target->get_type();
}

int fs_proxy::map(u64 offset, u64 len, int prot, int flags, u64 *vaddr)
{
    return m_target->map(offset, len, prot, flags, vaddr);
}

void fs_proxy::pread(void *buf, u64 offset, u64 size)
{
    m_target->pread(buf, offset, size);
}

bool fs_proxy::readable()
{
    return m_target->readable();
}

bool fs_proxy::writable()
{
    return m_target->writable();
}

bool fs_proxy::has_exception()
{
    return m_target->has_exception();
}

int fs_proxy::wait(select_waiter *w, int kind)
{
    return m_target->wait(w, kind);
}

void fs_proxy::wake(int kind)
{
    m_target->wake(kind);
}

fs_proxy::~fs_proxy()
{
}

fs_proxy::fs_proxy(fs_file *target)
    : fs_file(target->m_name, target->m_io_max, 0, 4), m_target(target)
{
}

u64 elf_file::get_auth_id()
{
    return 0;
}

int elf_file::validate()
{
    if (m_elf == 0) {
        m_elf = new (std::nothrow) elf_reader(this);
        if (m_elf == 0)
            return 13;
    }
    if (!m_elf->is_valid())
        return 5;
    if (m_elf->m_ehdr.e_type != 2)
        return 6;
    unsigned int n = m_elf->m_ehdr.e_phnum;
    if (n == 0)
        return 5;
    for (unsigned int i = 0; i < n; i++) {
        elf64_phdr ph;
        if (!m_elf->get_phdr(i, &ph))
            return 6;
        if (m_io_max < ph.p_offset || ph.p_offset + ph.p_filesz > m_io_max)
            return 6;
    }
    return 0;
}

elf_file::~elf_file()
{
    if (m_elf != 0) {
        delete m_elf;
        m_elf = 0;
    }
}

elf_file::elf_file(fs_file *target)
    : fs_proxy(target), m_elf(0)
{
    m_error = 0;
}

elf_file::elf_file(const elf_file &o)
    : fs_proxy(o.m_target), m_elf(0)
{
    m_elf = new (std::nothrow) elf_reader(*o.m_elf);
    if (m_elf == 0)
        m_error = 13;
    m_error = 0;
}
