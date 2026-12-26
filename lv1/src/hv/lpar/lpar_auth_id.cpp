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
u64 get_lpar_auth_id(u64 lpar, u64 *auth_id)
{
    lpar_repository_name n(0x73730000, 0x6C61696400000000UL, lpar, 0);
    lpar_repository_value v;
    u64 rc = lpar_repository_get(1, &n, &v, 0);
    if (rc == 0) {
        *auth_id = v.data[0];
        return rc;
    }
    if (lpar != 1)
        return rc;
    *auth_id = 0x1070000001000001UL;
    return 0;
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
