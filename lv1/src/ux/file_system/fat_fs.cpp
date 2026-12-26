#define FS_FILE_CONTROL_ARGS
#include "ux_fat_fs.h"

#define FAT_FS_CC "../src/UX/file_system/lv1_storage/fat_fs/fat_fs.cc"

int ux_strcmp(const char *a, const char *b);

static const int g_lfn_offsets[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };

u64 fat_fs::cluster_of(u64 sector)
{
    if (sector < m_data_start)
        return 0;
    return (sector - m_data_start) / m_boot.sectors_per_cluster + 2;
}

inline int fat_fs::read_cached(u64 sector, u64 buf, u64 count, u64 *done, Process *p)
{
    if (sector == m_fat_cached && buf == m_fat_buf) {
        *done = bytes_per_sector();
        return 0;
    }
    *done = 0;
    int rc = m_region->read(bytes_per_sector() * sector, bytes_per_sector() * count, buf, 0, done, p);
    if (rc != 0) {
        if (buf == m_fat_buf)
            m_fat_cached = -1;
    } else if (buf == m_fat_buf) {
        m_fat_cached = sector;
    }
    return rc;
}

int fat_fs::read_sectors(u64 sector, u64 buf, u64 count, u64 *done, Process *p)
{
    return read_cached(sector, buf, count, done, p);
}

fat_fs::~fat_fs()
{
    if (m_fat_buf != 0)
        std::free((void *)m_fat_buf);
}

bool fat_fs::mount()
{
    wait_queue_lock lock(&m_queue);
    if (m_fat_start != 0 && m_root != 0 && m_data_start != 0 && m_fat_entries != 0 &&
        m_cluster_bytes != 0 && m_fat_buf != 0)
        return true;
    storage_region *r = m_region;
    if (!r->ready() && r->open() != 0)
        return false;
    u64 n = 0;
    fat_boot_sector *b = &m_boot;
    if (m_region->read(0, 512, (u64)b, 0, &n, 0) != 0 ||
        fat_swap16(b->bytes_per_sector) != 0x200 ||
        b->fs_type[0] != 'F' || b->fs_type[1] != 'A' || b->fs_type[2] != 'T' ||
        b->fs_type[3] != '1' || b->fs_type[4] != '6' ||
        b->signature != 0x55AA)
        return false;
    u64 root = fat_swap16(b->fat_sectors) * b->fats + fat_swap16(b->reserved_sectors);
    m_fat_start = root;
    m_root->m_sector = root;
    u64 bps = bytes_per_sector();
    u64 root_bytes = (fat_swap16(b->root_entries) * 32) & 0x1FFFE0;
    m_first_cluster = 2;
    m_fat_entries = bps >> 1;
    m_data_start = m_fat_start + root_bytes / bps;
    m_cluster_bytes = bps * b->sectors_per_cluster;
    m_fat_buf = (u64)std::malloc(bps);
    return true;
}

inline int fat_fs::next_cluster(u64 cluster, u64 *next)
{
    u64 per = m_fat_entries;
    u64 buf = m_fat_buf;
    u64 n = 0;
    u64 sector = fat_swap16(m_boot.reserved_sectors) + cluster / per;
    int rc = read_cached(sector, buf, 1, &n, 0);
    if (rc != 0)
        return rc;
    *next = fat_swap16(((u16 *)m_fat_buf)[cluster % m_fat_entries]);
    return 0;
}

int fat_fs::fat_next(u64 cluster, u64 *next)
{
    return next_cluster(cluster, next);
}

int fat_fs::cluster_at(u64 first, u64 offset, u64 *cluster)
{
    u64 hops = offset / m_cluster_bytes;
    u64 c = first;
    for (u64 i = 0; i < hops; i++) {
        u64 next;
        int rc = next_cluster(c, &next);
        c = next;
        if (rc != 0)
            return rc;
        if (c - 0x10000 + 8 <= 7) {
            UX_ERROR(FAT_FS_CC, 342, "FAT is broken?\n");
            return 9;
        }
        if ((u16)c == 0xFFF7) {
            UX_ERROR(FAT_FS_CC, 347, "bad cluster (%ld)\n", c);
            return 9;
        }
    }
    *cluster = c;
    return 0;
}

int fat_fs::read(u64 first, u64 offset, u64 buf, u64 size, u64 *done, Process *p)
{
    *done = 0;
    u64 bps = bytes_per_sector();
    u64 n = 0;
    int rc = 0;
    if (offset != offset / bps * bps) {
        u64 c = 0;
        rc = cluster_at(first, offset, &c);
        if (rc != 0)
            return rc;
        u64 sector = first_sector(c) + offset % m_cluster_bytes / bps;
        rc = read_cached(sector, m_fat_buf, 1, &n, 0);
        if (rc != 0)
            return rc;
        u64 head = ((offset + bps - 1) & -bps) - offset;
        u64 len = size > head ? head : size;
        n = 0;
        if (p != 0) {
            int r = p->copy_user(buf, (char *)(bps + m_fat_buf - head), len, 1, 1, &n);
            if (r != 0)
                return r;
        } else {
            memcpy_stub((void *)buf, (void *)(bps + m_fat_buf - len), len);
            n = len;
        }
        *done += n;
        if (len != n)
            return rc;
        size -= len;
        buf += len;
        offset += len;
    }
    if (size == 0)
        return 0;
    while (bytes_per_sector() <= size) {
        u64 c = 0;
        rc = cluster_at(first, offset, &c);
        if (rc != 0)
            return rc;
        if (c == 0 || c - 0x10000 + 8 <= 7)
            return -35;
        u64 next = 0;
        rc = cluster_at(first, offset, &next);
        if (rc != 0)
            return rc;
        u64 start = first_sector(next) + offset % m_cluster_bytes / bytes_per_sector();
        u64 count = 0;
        u64 cur = c;
        for (u64 s = start;; ) {
            u64 prev = cur;
            count += m_boot.sectors_per_cluster - (s - first_sector(cur));
            if (count * bytes_per_sector() > size) {
                count = size / bytes_per_sector();
                break;
            }
            int r = fat_next(cur, &next);
            if (r != 0)
                return r;
            cur = next;
            if (prev + 1 != next)
                break;
            s = first_sector(prev + 1);
        }
        n = 0;
        rc = read_cached(start, buf, count, &n, p);
        if (rc != 0)
            return rc;
        *done += n;
        u64 len = count * bytes_per_sector();
        if (len != n)
            return rc;
        size -= len;
        if (size == 0)
            return rc;
        offset += len;
        buf += len;
    }
    u64 c = 0;
    rc = cluster_at(first, offset, &c);
    if (rc != 0)
        return rc;
    if (c == 0 || c - 0x10000 + 8 <= 7)
        return -35;
    u64 c2 = 0;
    rc = cluster_at(first, offset, &c2);
    if (rc != 0)
        return rc;
    u64 sector = first_sector(c2) + offset % m_cluster_bytes / bytes_per_sector();
    rc = read_cached(sector, m_fat_buf, 1, &n, 0);
    if (rc != 0)
        return rc;
    n = 0;
    if (p != 0) {
        p->copy_user(buf, (char *)m_fat_buf, size, 1, 1, &n);
    } else {
        memcpy_stub((void *)buf, (void *)m_fat_buf, size);
        n = size;
    }
    *done += n;
    return rc;
}

fat_dir::~fat_dir()
{
}

fat_dir::fat_dir(const char *name, fat_fs *fs, u64 sector)
    : fs_dir(name, 0, 1), m_fs(fs), m_sector(sector), m_sectors(0)
{
}

int fat_dir::long_name(u64 sector, u64 base, u64 index, u8 *entry, char *name)
{
    u8 buf[m_fs->bytes_per_sector()];
    u64 seq = 0;
    for (;;) {
        if (index == 0) {
            if (sector == 0)
                return -3;
            sector--;
            u64 n = 0;
            int rc = m_fs->read_sectors(sector + base, (u64)buf, 1, &n, 0);
            if (rc != 0)
                return rc;
            index = m_fs->bytes_per_sector() >> 5;
            entry = buf + 32 * index;
        }
        entry -= 32;
        u8 ord = entry[0];
        if (seq + 1 != (u64)(ord & 0xF))
            return -3;
        for (int i = 0; i < 13; i++)
            name[i] = entry[g_lfn_offsets[i]];
        if (ord & 0x40)
            return 0;
        name += 13;
        index--;
        seq = ord & 0xF;
    }
}

int fat_dir::find(const char *path, fs_node **out, u64 sector, u8 *buf)
{
    char name[256];
    char lname[256];
    u64 hop = 0;
    split_path(path, name);
    for (;;) {
        if (m_sectors <= hop)
            return -3;
        fat_fs *fs = m_fs;
        for (u64 s = 0; s < fs->m_boot.sectors_per_cluster; s++) {
            u64 n = 0;
            int rc = fs->read_sectors(sector + s, (u64)buf, 1, &n, 0);
            if (rc != 0)
                return rc;
            fs = m_fs;
            u64 per = (fs->bytes_per_sector() >> 5) & 0x7FF;
            u8 *e = buf;
            for (u64 i = 0; i < per; i++, e += 32) {
                if (e[0] == 0)
                    return -3;
                if (e[0] == '.' || (e[11] == 15 && e[12] == 0 && fat_le16(e + 26) == 0))
                    continue;
                rc = long_name(s, sector, i, e, lname);
                if (rc != 0)
                    return rc;
                if (ux_strcmp(name, lname) != 0) {
                    fs = m_fs;
                    continue;
                }
                u16 cluster = fat_le16(e + 26);
                if ((e[11] & 0x10) && cluster != 0) {
                    const char *rest = ux_strnchr(path, '/', 256);
                    return find(rest + 1, out,
                                (cluster - 2) * m_fs->m_boot.sectors_per_cluster + m_fs->m_data_start,
                                buf);
                }
                u32 size = e[28] | (e[29] << 8) | (e[30] << 16) | (e[31] << 24);
                fat_file *f = new (std::nothrow) fat_file(name, size, m_fs, cluster);
                if (f == 0)
                    return 13;
                *out = f;
                return 0;
            }
        }
        u64 c = fs->cluster_of(sector);
        if (c != 0) {
            u64 next = c;
            int rc = m_fs->fat_next(c, &next);
            if (rc != 0)
                return rc;
            if (next - 0x10000 + 8 <= 7 || next == 0xFFF7)
                return -35;
            hop++;
            sector = m_fs->first_sector(next);
        } else {
            hop++;
            sector += m_fs->m_boot.sectors_per_cluster;
        }
    }
}

int fat_dir::lookup(const char *path, fs_node **out, int)
{
    fat_fs *fs = m_fs;
    if (fs->m_fat_start == 0 || fs->m_root == 0 || fs->m_data_start == 0 ||
        fs->m_fat_entries == 0 || fs->m_cluster_bytes == 0 || fs->m_fat_buf == 0) {
        if (!fs->mount())
            return -32;
        fs = m_fs;
        m_sectors = ((fat_swap16(fs->m_boot.root_entries) * 32) & 0x1FFFE0) / fs->m_cluster_bytes;
        if (m_sectors == 0)
            m_sectors = 1;
    }
    u8 buf[fs->bytes_per_sector()];
    int rc = find(path, out, m_sector, buf);
    if (rc == 0)
        return 1;
    return rc;
}

int fat_file::read(u64 addr, u64 size, u64 offset, u64 *done)
{
    Process *p = current_pthread()->m_process;
    s64 fsize = m_io_max;
    if (fsize <= offset) {
        *done = 0;
        return 0;
    }
    if (offset + size > fsize)
        size = fsize - offset;
    u64 n = 0;
    u64 total = 0;
    s64 got = 0;
    while (total < size) {
        u64 len = size - total;
        n = 0;
        int rc = m_fs->read(m_cluster, offset, addr, len, &n, p);
        offset += len;
        addr += len;
        if (rc != 0) {
            got = total;
            if (total == 0)
                return rc;
            break;
        }
        if (n != len) {
            got = total + n;
            break;
        }
        total += len;
        got = total;
    }
    *done = got;
    return 0;
}

int fat_file::write(u64, u64, u64, u64 *)
{
    return -20;
}

void fat_file::pread(void *, u64, u64)
{
}

int fat_file::close(bool *destroy)
{
    int rc = fs_file::close(0);
    if (rc == 0 && m_open_count == 0)
        *destroy = true;
    return rc;
}

fat_file::~fat_file()
{
}

fat_file::fat_file(const char *name, u64 size, fat_fs *fs, u64 cluster)
    : fs_file(name, size, 0, 0), m_fs(fs), m_cluster(cluster)
{
}

int ux_control(int fd, int cmd, u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6)
{
    Process *p = current_pthread()->m_process;
    fs_file *f = (fs_file *)p->get_file(fd);
    int rc = -1;
    if (f != 0) {
        rc = f->control(cmd, a1, a2, a3, a4, a5, a6);
        if (rc == -20)
            rc = -11;
    }
    return rc;
}

fat_fs::fat_fs(storage_region *region, const char *name, u64)
    : m_region(region), m_fat_start(0), m_root(0), m_data_start(0), m_fat_entries(0),
      m_cluster_bytes(0), m_fat_buf(0), m_fat_cached(-1)
{
    memset_stub(&m_boot, 0, sizeof m_boot);
    fs_dir *top = (fs_dir *)fs_core::instance()->m_root;
    m_root = new (std::nothrow) fat_dir(name, this, m_fat_start);
    top->add(m_root);
}
