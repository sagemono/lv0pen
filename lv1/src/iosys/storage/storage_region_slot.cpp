#include "iosys_storage.h"

bool storage_region_slot::overlaps(storage_region_slot *o)
{
    u64 start = m_start;
    bool r = false;
    u64 ostart = o->m_start;
    if (start + m_size >= ostart)
        return start < ostart + o->m_size;
    return r;
}

u64 storage_region_slot::get_acl(u64 index, u64 *laid, u64 *rights)
{
    if (index > 7 || !m_acl[index].valid)
        return -6;
    *laid = m_acl[index].laid;
    *rights = m_acl[index].rights;
    return 0;
}

long storage_region_slot::add_acl(u64 laid, u64 rights)
{
    for (int i = 0; i < 8; i++)
        if (m_acl[i].laid == laid && m_acl[i].valid) {
            m_acl[i].rights = rights;
            return 0;
        }
    for (int i = 0; i < 8; i++)
        if (!m_acl[i].valid) {
            m_acl[i].laid = laid;
            m_acl[i].rights = rights;
            m_acl[i].valid = true;
            return 0;
        }
    return -2;
}

long storage_region_slot::remove_acl(u64 laid)
{
    for (int i = 0; i < 8; i++)
        if (__builtin_expect(m_acl[i].laid == laid, 0) && m_acl[i].valid) {
            m_acl[i].laid = 0;
            m_acl[i].rights = 0;
            m_acl[i].valid = false;
            return 0;
        }
    return -6;
}

long storage_region_slot::find_acl(u64 laid, u64 *rights)
{
    int rc = -6;
    for (int i = 0; i < 8; i++)
        if (m_acl[i].laid == laid && m_acl[i].valid) {
            *rights = m_acl[i].rights;
            rc = 0;
            break;
        }
    return rc;
}

storage_region_slot::storage_region_slot(storage_device *d, u64 start, u64 size, bool crypto,
                                         bool persist)
    : m_28(0), m_30(0), m_device(d), m_start(start), m_size(size), m_valid(true),
      m_crypto(crypto), m_persist(persist)
{
    memset_stub(m_acl, 0, sizeof m_acl);
}
