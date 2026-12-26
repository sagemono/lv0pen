#ifndef LV1_GBE_WORK_H
#define LV1_GBE_WORK_H

typedef unsigned long u64;

class gbe_work {
public:
    char *m_region;
    u64 m_io;
    u64 m_size;
    u64 m_cursor;

    gbe_work();
    u64 allocate(u64 size, u64 align);
    void init(u64 order);
};

extern gbe_work *g_gbe_work;
gbe_work *get_gbe_work();

#endif
