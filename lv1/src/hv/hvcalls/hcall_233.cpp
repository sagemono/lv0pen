#include "hvcall.h"
#include "ref.h"
#include "hvcall_record.h"

#define LV1_ILLEGAL_PARAMETER   (-17)

struct hcall_233_table {
    u64 pad0;
    u64 *word[7];
};
extern hcall_233_table *g_hcall_233_table;

u64 lv1_hcall_233(unsigned int index, u64 *value)
{
    hcall_233_table *t = g_hcall_233_table;
    u64 r = LV1_STATUS(1, LV1_ILLEGAL_PARAMETER);
    if (index <= 6) {
        swap_pointer(&t->word[index], value);
        r = 0;
    }
    return r;
}

HVCALL_RECORD(g_hvcall_233, 233, lv1_hcall_233);
