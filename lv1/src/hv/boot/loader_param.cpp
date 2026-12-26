#include "loader_param.h"
#include "console.h"
#include "cellos_std.h"

static inline int param_strncmp(const char *s1, const char *s2, int n)
{
    int i, r;
    for (i = 0;; i++) {
        r = n - i;
        if (s1[i] != s2[i])
            break;
        if (i == n)
            break;
        if (s1[i] == 0)
            return 0;
    }
    return r;
}

__attribute__((used)) inline int loader_param_get(loader_param_table *t, const char *name, u64 *value)
{
    u64 sum = 0;
    for (int i = 0; i < 32; i++) {
        unsigned char c = name[i];
        if (c == 0)
            break;
        sum += c;
    }
    u64 slot = sum & 127;
    int n = 0;
    for (;;) {
        loader_param *p = &t->params[slot];
        if (param_strncmp(p->name, name, 32) == 0) {
            *value = t->params[slot].value;
            return 1;
        }
        if (n++ == 127)
            return 0;
        slot = (slot + 1) & 127;
    }
}

static inline int loader_param_update(loader_param_table *t, const char *name, u64 value)
{
    u64 sum = 0;
    for (int i = 0; i < 32; i++) {
        unsigned char c = name[i];
        if (c == 0)
            break;
        sum += c;
    }
    u64 slot = sum & 127;
    int n = 0;
    for (;;) {
        loader_param *p = &t->params[slot];
        if (param_strncmp(p->name, name, 32) == 0) {
            t->params[slot].value = value;
            return 1;
        }
        if (n++ == 127)
            return 0;
        slot = (slot + 1) & 127;
    }
}

extern loader_param_table g_loader_params;

loader_param_table *loader_params()
{
    return &g_loader_params;
}

int loader_param_set(loader_param_table *t, const char *name, u64 value)
{
    u64 sum = 0;
    for (int i = 0; i < 32; i++) {
        unsigned char c = name[i];
        if (c == 0)
            break;
        sum += c;
    }
    u64 slot = sum & 127;
    int n;
    for (n = 128; n != 0; n--) {
        if (t->params[slot].name[0] == 0)
            break;
        slot = (slot + 1) & 127;
    }
    if (n == 0) {
        console_puts("loader parameter full (");
        g_console.set_base(10);
        put_long(128);
        console_puts(")\n");
        abort();
    }
    int i;
    for (i = 0; i < 32; i++) {
        t->params[slot].name[i] = name[i];
        if (name[i] == 0)
            break;
    }
    if (i == 32)
        t->params[slot].name[31] = 0;
    t->params[slot].value = value;
    return 1;
}

struct self_link {
    self_link *next;
    self_link *prev;
    self_link() : next(this), prev(this) { }
};

int loader_param_parse(loader_param_table *t, const char *text, u64 size)
{
    if (text == 0 || size == 0 || size > 4096)
        return 0;
    char name[128];
    self_link parsing;
    char value[128];
    char line[128];
    t->cur = text;
    t->end = text + size;
    for (;;) {
        char *p = line;
        for (int len = 0;; ) {
            self_link reading;
            if (t->cur >= t->end)
                return 1;
            char c = *t->cur++;
            *p = c;
            if (++len > 128)
                return 1;
            if (c == ' ' || c == '\t' || c == '\r')
                continue;
            if (c == '\n') {
                if (line[0] == '#') {
                    p = line;
                    continue;
                }
                break;
            }
            p++;
        }
        *p = 0;
        self_link splitting;
        name[0] = 0;
        value[0] = 0;
        char *d = name;
        int equals = 0;
        for (int i = 0; line[i] != 0 && i < 127; i++) {
            if (line[i] == '=') {
                if (equals++ > 0)
                    goto next;
                *d = 0;
                d = value;
            } else {
                *d++ = line[i];
            }
        }
        *d = 0;
        if (name[0] == 0 || value[0] == 0)
            continue;
        {
            int base = 10;
            const char *s = value;
            if (value[0] == '0' && value[1] == 'x') {
                base = 16;
                s = value + 2;
            }
            u64 v = 0;
            for (int i = 0; s[i] != 0 && i < 17; i++) {
                char c = s[i];
                if (base == 16) {
                    if (c >= '0' && c <= '9')
                        v = v * 16 + (c - '0');
                    else if (c >= 'a' && c <= 'f')
                        v = v * 16 + 10 + (c - 'a');
                    else if (c >= 'A' && c <= 'F')
                        v = v * 16 + 10 + (c - 'A');
                    else
                        goto next;
                } else {
                    if (c >= '0' && c <= '9')
                        v = v * base + (c - '0');
                    else
                        goto next;
                }
            }
            loader_param_set(t, name, v);
        }
    next:;
    }
}

static inline u64 param_value(loader_param_table *t, const char *name)
{
    u64 value = 0;
    loader_param_get(t, name, &value);
    return value;
}

u64 mmio_map_allow(loader_param_table *t)
{
    return param_value(t, "sys.mmio.map_allow");
}

u64 memory_size(loader_param_table *t)
{
    return param_value(t, "mu.1.size");
}

u64 ioif1_address(loader_param_table *t)
{
    return param_value(t, "be.0.ioif1.addr");
}

u64 bp_base(loader_param_table *t)
{
    return param_value(t, "be.0.bp_base");
}

bool platform_mode_zero(loader_param_table *t)
{
    return param_value(t, "sys.platform.mode") == 0;
}

extern const char default_loader_params[];
extern const char default_loader_params_end[];

void loader_param_init(loader_param_table *t, loader_info *info)
{
    t->cur = 0;
    t->end = 0;
    memset_stub(t->params, 0, sizeof t->params);
    if (info == 0 || info->version <= 9)
        return;
    loader_param_parse(t, info->params, info->params_size);
    const char *text = default_loader_params;
    u64 size = default_loader_params_end - default_loader_params;
    u64 sd = 0;
    loader_param_get(t, "sys.ac.sd", &sd);
    if (sd == 0) {
        loader_param_update(t, "sys.cellos.flags", 0xFFFF);
    } else if (info->sd_params_size != 0) {
        loader_param_parse(t, info->sd_params, info->sd_params_size);
        return;
    }
    loader_param_parse(t, text, size);
}

void loader_params_init(loader_info *info)
{
    loader_param_init(&g_loader_params, info);
}
