#ifndef LV1_POST_H
#define LV1_POST_H

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

typedef void (*ctor_fn)();
extern ctor_fn s12_ctors_start[];
extern ctor_fn s12_ctors_end[];

void run_static_constructors();

void print_boot_banner();

void boot_init_table_init(u32 threads);
void run_boot_init_table();
void iic_init();

void hcall_233_table_init();
void spe_objects_init();
void spe_pool_init();
void construct_spu_objects();
void iso_scheduler_init();

#endif
