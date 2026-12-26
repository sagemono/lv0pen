#include "ux_certified_file.h"

#define CF_FILE "../../src/UX/selective/secure/certified_file.cc"

certified_file::certified_file(fs_file *f)
{
    m_file = f;
}

int certified_file::validate()
{
    m_file->pread(&m_header, 0, 32);
    if (m_header.magic != 0x53434500) {
        UX_ERROR(CF_FILE, 38, "This is not certified_file\n");
        return 6;
    }
    if (m_header.version != 2) {
        UX_ERROR(CF_FILE, 43, "CF version mismatch\n");
        return 6;
    }
    if (m_header.category != 1) {
        UX_ERROR(CF_FILE, 48, "CF category mismatch\n");
        return 6;
    }
    if (m_header.ext_header_size & 0xF) {
        UX_ERROR(CF_FILE, 53, "incorrect ext_header_size\n");
        return 6;
    }
    if (m_header.file_offset < 32) {
        UX_ERROR(CF_FILE, 58, "incorrect file_offset\n");
        return 6;
    }
    if (m_file->m_io_max - 32 < m_header.file_size) {
        UX_ERROR(CF_FILE, 64, "incorrect file_size\n");
        return 6;
    }
    return 0;
}

certified_file::~certified_file()
{
}
