#include "iosys_sb_flash.h"
#include "console.h"
#include "cellos_std.h"

s64 get_dbgcard_bridge(s64);
s64 sub_232AA4();
s64 pci_device__add_mem_bar(s64 , char, s64, char);
s64 auto_release_object__add_ref(u64);
s64 auto_release_object__release(u64);
s64 rsx_glue_object(u64);
s64 rsx_client_user_address(u64);
s64 rsx_client_ramin_address(u64);
s64 rsx_client_op_205c48(u64);
s64 rsx_client_op_205c78(u64);
s64 rsx_client_op_206150(u64);
s64 rsx_client_op_205d2c(u64);
s64 rsx_client_page_size(u64);
s64 rsx_client_region_size(u64);
s64 slot_table__get(u64, u64, u64);

s64 sub_288A90();
s64 sub_288A98(s64 a1);
s64 sub_288AA0(s64 a1);
s64 sub_288AA8(s64 a1);
s64 sub_288AB0(s64 a1);
s64 sub_288AB8();

s64 sub_2887C0(s64 a1)
{
  s64 result;
  unsigned int *v2;
  s64 v3;
  s64 v4;
  s64 i;
  s64 v7;
  s64 v8;
  s64 v9;
  s64 v10;
  s64 v11;
  s64 v12;
  s64 v13;
  s64 v14;
  s64 v15;
  s64 v16;
  s64 v17;
  s64 v18;
  s64 v19;

  result = sub_232AA4();
  v2 = (unsigned int *)result;
  if ( result != 0 && *(u8 *)(result + 200) != 0 )
  {
    result = rsx_glue_object((u64)(0));
    v3 = result;
    if ( result != 0 )
    {
      v4 = (s64)loader_params();
      v19 = 0;
      if ( v4 != 0 && (u8)(s64)loader_param_get((loader_param_table *)(v4), (const char *)(((u64)"sys.ac.sd")), (u64 *)(&v19)) != 0 && v19 != 1 )
        v19 = 0;
      for ( i = 2; i != 8; ++i )
      {
        result = slot_table__get((u64)(&v18), (u64)(v3), (u64)(i));
        v7 = v18;
        if ( v18 != 0 )
        {
          auto_release_object__add_ref((u64)(v18));
          auto_release_object__release((u64)(v7));
          v8 = rsx_client_ramin_address((u64)(v7));
          v9 = rsx_client_user_address((u64)(v7));
          v10 = rsx_client_region_size((u64)(v7));
          v11 = rsx_client_page_size((u64)(v7));
          v12 = rsx_client_op_205c78((u64)(v7));
          v13 = rsx_client_op_205c48((u64)(v7));
          v14 = rsx_client_op_205d2c((u64)(v7));
          v15 = rsx_client_op_206150((u64)(v7));
          v16 = (**(s64 (***)(unsigned int *, u64, u64, u64, s64, s64, u64))(*(u64 *)v2 + 144LL))(
                  v2,
                  v2[51],
                  v2[52],
                  v2[53],
                  4173,
                  33279,
                  0);
          v17 = v16;
          if ( v16 == 0 )
            return auto_release_object__release((u64)(v7));
          if ( (unsigned int)(i - 5) <= 2 && (v19 != 1 || get_dbgcard_bridge((s64)(v16)) != 0) )
          {
            *(u8 *)(v17 + 344) = 1;
            *(u8 *)(v17 + 345) = 0;
          }
          else
          {
            *(u8 *)(v17 + 344) = 1;
            *(u8 *)(v17 + 345) = 1;
          }
          pci_device__add_mem_bar((s64)(v17), (char)(0), (s64)(v10), (char)(0));
          *(u64 *)(v17 + 192) = v8;
          *(u32 *)(v17 + 184) = 2;
          pci_device__add_mem_bar((s64)(v17), (char)(1), (s64)(v11), (char)(0));
          *(u64 *)(v17 + 216) = v9;
          *(u32 *)(v17 + 208) = 2;
          if ( v14 != 0 )
          {
            pci_device__add_mem_bar((s64)(v17), (char)(2), (s64)(v15), (char)(0));
            *(u64 *)(v17 + 240) = v14;
            *(u32 *)(v17 + 232) = 2;
          }
          if ( v12 != 0 )
          {
            pci_device__add_mem_bar((s64)(v17), (char)(3), (s64)(v13), (char)(0));
            *(u32 *)(v17 + 256) = 2;
            *(u64 *)(v17 + 264) = v12;
          }
          result = auto_release_object__release((u64)(v7));
        }
      }
    }
  }
  return result;
}

s64 sub_288A90()
{
  return 0;
}

s64 sub_288A98(s64 a1)
{
  return *(u64 *)(a1 + 8);
}

s64 sub_288AA0(s64 a1)
{
  return *(u64 *)(a1 + 24);
}

s64 sub_288AA8(s64 a1)
{
  return *(u64 *)(a1 + 16);
}

s64 sub_288AB0(s64 a1)
{
  return *(u64 *)(a1 + 32);
}

s64 sub_288AB8()
{
  return 56;
}
