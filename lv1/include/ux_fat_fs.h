#ifndef LV1_UX_FAT_FS_H
#define LV1_UX_FAT_FS_H

#include "ux_storage_region.h"
#include "ux_wait_queue.h"

struct fat_boot_sector {
    u8 jump[3];
    u8 oem[8];
    u16 bytes_per_sector;
    u8 sectors_per_cluster;
    u16 reserved_sectors;
    u8 fats;
    u16 root_entries;
    u16 total_sectors;
    u8 media;
    u16 fat_sectors;
    u8 pad[0x1E];
    u8 fs_type[8];
    u8 code[0x1C0];
    u16 signature;
} __attribute__((packed));

static inline u16 fat_swap16(u16 v)
{
    return (u16)((v << 8) | (v >> 8));
}

static inline u16 fat_le16(const u8 *p)
{
    return (u16)(p[0] | (p[1] << 8));
}

class fat_dir;

class fat_fs {
public:
    fat_fs(storage_region *region, const char *name, u64 flags);
    virtual ~fat_fs();

    u64 cluster_of(u64 sector);
    int read_sectors(u64 sector, u64 buf, u64 count, u64 *done, Process *p);
    bool mount();
    int fat_next(u64 cluster, u64 *next);
    inline int read_cached(u64 sector, u64 buf, u64 count, u64 *done, Process *p);
    inline int next_cluster(u64 cluster, u64 *next);
    int cluster_at(u64 first, u64 offset, u64 *cluster);
    int read(u64 first, u64 offset, u64 buf, u64 size, u64 *done, Process *p);

    u64 bytes_per_sector() { return fat_swap16(m_boot.bytes_per_sector); }
    u64 first_sector(u64 cluster)
    {
        return (cluster - 2) * m_boot.sectors_per_cluster + m_data_start;
    }

    storage_region *m_region;
    fat_boot_sector m_boot;
    u64 m_fat_start;
    fat_dir *m_root;
    u64 m_data_start;
    u64 m_first_cluster;
    u64 m_fat_entries;
    u64 m_cluster_bytes;
    u64 m_fat_buf;
    u64 m_fat_cached;
    wait_queue m_queue;
};

class fat_dir : public fs_dir {
public:
    fat_dir(const char *name, fat_fs *fs, u64 sector);
    virtual ~fat_dir();
    virtual int lookup(const char *path, fs_node **out, int flags);

    int long_name(u64 sector, u64 base, u64 index, u8 *entry, char *name);
    int find(const char *path, fs_node **out, u64 sector, u8 *buf);

    fat_fs *m_fs;
    u64 m_sector;
    u64 m_sectors;
};

class fat_file : public fs_file {
public:
    fat_file(const char *name, u64 size, fat_fs *fs, u64 cluster);
    virtual ~fat_file();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);
    virtual int close(bool *destroy);

    fat_fs *m_fs;
    u64 m_cluster;
};

#endif
