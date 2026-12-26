#ifndef LV1_HVCALL_H
#define LV1_HVCALL_H

typedef unsigned long u64;
typedef unsigned int u32;
typedef long s64;

#define LV1_STATUS(where, code)  (((u64)(where) << 32) | (u32)(code))
#define LV1_RESOURCE_SHORTAGE   (-2)
#define LV1_NO_ENTRY            (-6)
#define LV1_DUPLICATE_ENTRY     (-7)
#define LV1_INTERNAL_ERROR      (-32768)

struct hvcall_frame {
    u64 hdr[3];
    u64 in[21];
    u64 out[8];
};

struct hvcall_entry {
    int number;
    void (*handler)(hvcall_frame *f);
};

void register_hvcalls(int count, hvcall_entry *entries);

#include "linear_table.h"
typedef linear_table_detail::table id_table;

#endif
