#ifndef LV1_UX_USER_PROGRAM_LOADER_H
#define LV1_UX_USER_PROGRAM_LOADER_H

#include "ux_runtime.h"

class elf_file;
class fs_file;
class AddressProtectionDomain;

class ux_loader {
public:
    ux_loader();
    u64 entry();
    int clone(ux_loader *from);
    int prepare(fs_file *f);
    int load(AddressProtectionDomain *apd, u64 *brk, u64 *start, int *pages);
    void destroy();

    elf_file *m_file;
};

#endif
