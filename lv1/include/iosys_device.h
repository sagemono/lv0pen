#ifndef LV1_IOSYS_DEVICE_H
#define LV1_IOSYS_DEVICE_H

#include "spin_lock.h"
#include "io_allocater.h"

typedef unsigned char u8;
typedef unsigned int u32;

class iosys_mapped_region;

class iosys_reserved_region : public io_list_node<iosys_reserved_region> {
public:
    u64 m_40;
    u64 m_base;
    u64 m_size;
    u64 m_shift;
    io_list<iosys_mapped_region> m_mapped;

    iosys_reserved_region(u64 lpar, u64 base, u64 size, u64 shift, u64 b);
    virtual ~iosys_reserved_region();

    bool range_free(u64 addr, u64 size);
    void unmap(iosys_mapped_region *m);
    void print();
    iosys_mapped_region *nth(u64 n);
    u64 bus_address(u64 ea);
    iosys_mapped_region *find(u64 lpar, u64 ea);
    iosys_mapped_region *find_ea(u64 ea);
    bool contains_ea(u64 ea);
    iosys_mapped_region *find_bus(u64 bus);
    bool contains_bus(u64 bus);
    iosys_mapped_region *map(u64 lpar, u64 addr, u64 size, u64 ea, u64 unused, bool flags,
                             int unchecked);

    inline bool is_free(u64 addr, u64 size);
};

class iosys_mapped_region : public io_list_node<iosys_mapped_region> {
public:
    u64 m_offset;
    u64 m_ea;
    u64 m_size;
    bool m_flags;
    iosys_reserved_region *m_region;
    u64 m_io;
    u64 m_lock_count;

    iosys_mapped_region(u64 lpar, u64 offset, u64 size, u64 ea, bool flags, iosys_reserved_region *r)
        : io_list_node<iosys_mapped_region>(lpar, offset), m_offset(offset), m_ea(ea), m_size(size),
          m_flags(flags), m_region(r), m_io(0), m_lock_count(0) { }

    bool precedes(iosys_mapped_region *other);
    void print();
    u64 bus_address() { return m_region->m_base + m_offset; }
};

class iosys_device {
public:
    u64 m_id;
    spin_lock m_mmio_lock;
    iosys_reserved_region *m_mmio[8];
    spin_lock m_lock;
    io_list<iosys_reserved_region> m_dma;
    spin_lock m_open_lock;
    bool m_open;
    u64 m_owner;
    u64 m_io_space;

    iosys_device(u64 id);
    virtual ~iosys_device();
    virtual int open(u64 lpar);
    virtual int reopen(u64 lpar, u64 flags);
    virtual int close(u64 lpar);
    virtual int is_open();
    virtual int is_owner(u64 lpar);
    virtual int map_mmio(u64 addr, u64 size) = 0;
    virtual int map_mmio_region(u64 addr, u64 size, u64 flags, u64 *ea) = 0;
    virtual int unmap_mmio_region(u64 addr, u64 ea) = 0;
    virtual int unmap_mmio(u64 addr) = 0;
    virtual int allocate_io(u64 size, u64 *base, u64 shift, u64 lpar) = 0;
    virtual int map_io(u64 bus, u64 size, u64 shift, u64 flags, u64 *ea) = 0;
    virtual int unmap_io(u64 bus, u64 size, u64 shift, u64 ea, bool flag) = 0;
    virtual int release_io(u64 base) = 0;
    virtual int translate(u64 bus, u64 *io) = 0;
    virtual int io_of(u64 bus, u64 *io);
    virtual int put_ioptes(u64 io, u64 ea, u64 ioid, u64 flags, u64 size, u64 page);
    virtual int v18(u64 lpar);
    virtual int reserve_dma(u64 size, iosys_reserved_region **out, u64 shift, u64 lpar);
    virtual int map_dma(iosys_reserved_region *r, u64 offset, u64 size, u64 *ea,
                        iosys_mapped_region **out, u64 flags, u64 lpar);
    virtual int map_dma_at(iosys_reserved_region *r, u64 bus, u64 size, u64 ea,
                           iosys_mapped_region **out, u64 flags, u64 lpar);
    virtual int unmap_dma(iosys_mapped_region *m);
    virtual int unmap_dma_at(u64 lpar, u64 bus, iosys_mapped_region *m);
    virtual int release_dma(iosys_reserved_region *r);
    virtual iosys_reserved_region *find_dma(u64 bus);
    virtual iosys_mapped_region *find_mapped(u64 bus);

    u64 page_bytes(u64 shift);
    void release_all(u64 lpar);
    int release_dma_at(u64 a, u64 bus, u32 *status);
    int release_dma_locked(iosys_reserved_region *r);
    int unmap_dma_range(u64 lpar, u64 bus, u64 size, u32 *status);
    int unmap_dma_locked(iosys_mapped_region *m);
    int map_dma_locked(iosys_reserved_region *r, u64 offset, u64 size, u64 *ea,
                       iosys_mapped_region **out, u64 flags, u64 lpar);
    int reserve_dma_checked(u64 lpar, u64 size, u64 shift, u64 *base, u32 *status);
    int reserve_dma_locked(u64 size, iosys_reserved_region **out, u64 shift, u64 lpar);
    void unmap_all(u64 lpar);
    int unlock_dma(iosys_mapped_region *m, u64 bus, u64 size);
    int lock_dma(iosys_mapped_region *m, u64 bus, u64 size);
    int map_dma_at_locked(u64 lpar, u64 bus, u64 ea, u64 size, u64 flags, u32 *status);
    int map_mmio_slot(u64 slot, iosys_mapped_region **out, u64 flags, u64 lpar);
    iosys_mapped_region *nth_mapped(u64 lpar, int n);
    void add_mmio(u64 slot, u64 addr, u64 size);
    int map_mmio_slot_locked(u64 slot, iosys_mapped_region **out, u64 flags);
    void print();
    iosys_mapped_region *find_mapped_locked(u64 bus);
    iosys_mapped_region *find_mapped_ea(u64 ea);
    iosys_reserved_region *find_dma_locked(u64 bus);
    bool has_ea(u64 ea);
    u64 bus_address(u64 ea);
    iosys_reserved_region *nth_dma(u64 lpar, int n);
    u64 bus_of(u64 lpar, u64 ea);
    u64 contiguous_of(u64 lpar, u64 ea);
    int unmap_mmio_to(u64 lpar, u64 ea, u32 *status);
    int map_mmio_to(u64 lpar, u64 bus, u64 size, u64 shift, u64 *io, u64 *ea, u32 *status);
    int release(iosys_mapped_region *m);
    int map_reserved(u64 size, u64 *ea, iosys_mapped_region **out, u64 shift, u64 flags);
    void release_mmio(u64 lpar);
    void unmap_mmio_of(u64 lpar);
    int unmap_mmio_mapping(iosys_mapped_region *m);

    inline void release_dma_of(u64 lpar);
};

#endif
