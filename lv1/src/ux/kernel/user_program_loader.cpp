#include "ux_user_program_loader.h"
#include "ux_elf.h"
#include "ux_fs_core.h"

u64 core_page_size();

u64 g_ux_page_size = core_page_size();
u64 g_ux_four_pages = g_ux_page_size * 4;
u64 g_user_stack_size = g_ux_page_size * 3;
u64 g_user_stack_base = (1UL << 32) - g_user_stack_size;

#define LOADER_CC "../src/UX/Kernel/UserProgramLoader.cc"

class core_page_pool {
public:
    long allocate(core_status *st);
    int free(u64 addr, unsigned int npages);
};
extern core_page_pool *g_page_pool;
unsigned int dcache_line_shift();
void pulse_hid1();

ux_loader::ux_loader()
{
    m_file = 0;
}

u64 ux_loader::entry()
{
    return m_file->m_elf->m_ehdr.e_entry;
}

int ux_loader::clone(ux_loader *from)
{
    elf_file *f = new (std::nothrow) elf_file(*from->m_file);
    if (f == 0) {
        m_file = 0;
        return 13;
    }
    m_file = f;
    return fs_node_status(f);
}

int ux_loader::prepare(fs_file *file)
{
    elf_file *f = open_executable(file);
    int rc = -9;
    if (f == 0)
        return rc;
    rc = fs_node_status(f);
    if (rc != 0)
        return rc;
    if (f->validate() == 0) {
        m_file = f;
        return rc;
    }
    UX_ERROR(LOADER_CC, 69, "target file validation failed\n");
    return 6;
}

int ux_loader::load(AddressProtectionDomain *apd, u64 *brk, u64 *start, int *pages)
{
    unsigned int n = m_file->m_elf->m_ehdr.e_phnum;
    *pages = 0;
    *start = 0;
    core_status st(0, 0);
    if (n != 0) {
        core_page_pool *pool = g_page_pool;
        u64 page = g_page_size;
        for (unsigned int i = 0; i < n; i++) {
            elf64_phdr ph;
            u64 off = 0;
            m_file->m_elf->get_phdr(i, &ph);
            for (u64 size = ph.p_memsz; off < size; off += page) {
                long pg = pool->allocate(&st);
                ++*pages;
                if (pg == -1)
                    return st.code();
                u32 prot = (ph.p_flags & 1) ? 0xC : 0x8;
                if (ph.p_flags & 2)
                    prot |= 2;
                if (ph.p_flags & 4)
                    prot |= 1;
                if (ph.p_filesz > off) {
                    u64 len = ph.p_filesz - off;
                    m_file->pread((void *)pg, ph.p_offset + off, len > page ? page : len);
                }
                u64 line = 1UL << dcache_line_shift();
                for (u64 a = pg; a < pg + page; a += line)
                    __asm__ volatile("dcbf 0,%0" : : "r"(a) : "memory");
                __asm__ volatile("sync" : : : "memory");
                if (apd->map_range(ph.p_vaddr + off, pg, page, prot, &st) == -1) {
                    pool->free(pg, 1);
                    --*pages;
                    return st.code();
                }
            }
            pulse_hid1();
            if (!(ph.p_flags & 1))
                *brk = ph.p_vaddr + off;
        }
    }
    *start = m_file->get_auth_id();
    return 0;
}

void ux_loader::destroy()
{
    if (m_file != 0) {
        delete m_file;
        m_file = 0;
    }
    std::free(this);
}
