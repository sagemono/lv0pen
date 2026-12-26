#ifndef LV1_CPU_H
#define LV1_CPU_H

typedef unsigned long u64;

int l2_line_shift();
int icache_line_shift();
int dcache_line_shift();
long tb_clk();
long time_sec();
long time_msec();
long time_usec();
int max_large_page_sizes();
int virtual_address_bits();
int real_address_bits();
bool valid_large_page_sizes(int n, u64 shifts);
bool valid_rm_size(u64 size);
bool valid_page_shift(int shift);
u64 rmls_encoding(u64 size);
u64 modify_hid1(u64 value, u64 mask);
void pulse_hid1();
u64 modify_hid6(u64 value, u64 mask);

#endif
