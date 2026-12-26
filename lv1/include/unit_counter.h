#ifndef LV1_UNIT_COUNTER_H
#define LV1_UNIT_COUNTER_H

extern unsigned long g_iosys_unit_count;
extern unsigned long g_storage_vflash_units;
extern unsigned long g_address_space_units;
extern unsigned long g_logical_ppe_units;

struct iosys_unit {
    iosys_unit() { g_iosys_unit_count++; }
};

struct second_unit {
    second_unit() { g_storage_vflash_units++; }
};

struct address_space_unit {
    address_space_unit() { g_address_space_units++; }
};

struct logical_ppe_unit {
    logical_ppe_unit() { g_logical_ppe_units++; }
};

#endif
