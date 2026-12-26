#ifndef LV1_DRIVER_API_H
#define LV1_DRIVER_API_H

typedef unsigned long u64;

u64 put_iopte_real(u64 bus, u64 address, u64 real, u64 ioid, u64 flags);
u64 put_iopte(u64 bus, u64 address, u64 real, u64 ioid, u64 flags, int check);
u64 release_io_segment(u64 bus, u64 address, int check, int keep);
u64 allocate_io_segment_at(u64 address, u64 length, u64 bus, u64 size, u64 shift, u64 *out);
u64 allocate_partition_io_segment_at(u64 lpar, u64 address, u64 length, u64 bus, u64 size,
                                     u64 shift, bool fixed, u64 *out);
u64 allocate_partition_io_segment(u64 lpar, u64 bus, u64 size, u64 shift, u64 *out);

u64 unmap_partition_physical(u64 lpar, u64 address);
u64 map_partition_physical(u64 lpar, u64 address, u64 shift, u64 size, u64 *out);

#endif
