#include "heap.h"
#include "spin_lock.h"
#include "cellos_std.h"

struct lpar_repository_name {
    u64 id[4];

    lpar_repository_name(u64 a, u64 b, u64 c, u64 d)
    {
        u64 t[4] = { a, b, c, d };
        memcpy(id, t, sizeof id);
    }
};
struct lpar_repository_value {
    unsigned int lock;
    u64 data[2];

    lpar_repository_value() : lock(0) { memset(data, 0, sizeof data); }
};

u64 lpar_repository_get(u64 lpar, lpar_repository_name *n, lpar_repository_value *v,
                        int lock);
int storage_device__get_block_size();

u64 check_iso_enabled(u64 lpar, u64 mask)
{
    if (lpar == 1)
        return 0;
    lpar_repository_name n(0x73797300, 0x6C76310000000000UL, 0x69736F5F656E626CUL, lpar);
    lpar_repository_value v;
    if (__builtin_expect(lpar_repository_get(1, &n, &v, 0) != 0, 0))
        return (u32)-16;
    if (__builtin_expect((mask & v.data[0]) != mask, 0))
        return (u32)-4;
    return 0;
}

int console_discard(char *packet, unsigned short len)
{
    return storage_device__get_block_size();
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
