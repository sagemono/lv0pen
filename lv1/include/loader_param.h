#ifndef LV1_LOADER_PARAM_H
#define LV1_LOADER_PARAM_H

typedef unsigned long u64;

struct loader_param {
    char name[32];
    u64 value;
};

struct loader_param_table {
    const char *cur;
    const char *end;
    loader_param params[128];
};

struct loader_info {
    unsigned int version;
    char pad[60];
    const char *sd_params;
    u64 sd_params_size;
    const char *params;
    u64 params_size;
};

loader_param_table *loader_params();
#ifdef LOADER_PARAM_GET_BOOL
bool loader_param_get(loader_param_table *t, const char *name, u64 *value);
#else
int loader_param_get(loader_param_table *t, const char *name, u64 *value);
#endif
int loader_param_set(loader_param_table *t, const char *name, u64 value);
int loader_param_parse(loader_param_table *t, const char *text, u64 size);
u64 mmio_map_allow(loader_param_table *t);
u64 memory_size(loader_param_table *t);
u64 ioif1_address(loader_param_table *t);
u64 bp_base(loader_param_table *t);
bool platform_mode_zero(loader_param_table *t);
void loader_param_init(loader_param_table *t, loader_info *info);
void loader_params_init(loader_info *info);

#endif
