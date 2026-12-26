#include "iosys_sb_flash.h"
#include "console.h"
#include "cellos_std.h"

bool sub_2884B4();

bool sub_2884B4()
{
    loader_param_table *t = loader_params();
    u64 v;
    if (t == 0 || (u8)loader_param_get(t, "sys.lv1.iosys.pciex", &v) == 0 || v == 0)
        return false;
    console_puts("sys.lv1.iosys.pciex is ");
    g_console.set_base(10);
    put_long(v);
    console_puts("\n");
    return true;
}
