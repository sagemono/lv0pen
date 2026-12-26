#include "iosys_sb_flash.h"
#include "iosys_ioif.h"
#include "console.h"
#include "cellos_std.h"

s64 sub_232AA4();
s64 sub_233198(s64, s64);
int pcie_bus_create();
int pci_bus_create();
bool sub_2884B4();
s64 auto_release_object__add_ref(u64);
s64 auto_release_object__release(u64);
s64 rsx_glue_object(u64);
s64 slot_table__get(u64, u64, u64);
s64 slot_table__connect_0(u64, u64, u64, u64);
s64 slot_table__connect_1(u64, u64, u64, u64);
s64 slot_table__connect_global(s64, u64 *, u64, u64);

int sub_288544();
s64 sub_2885C0();
s64 sub_2885C8(u64 a1, s64 a2, u64 a3, s64 a4);

int sub_288544()
{
    ioif *io = new (std::nothrow) ioif;
    if (io == 0 || io->init() != 0)
        return -2;
    if (sub_2884B4())
        pcie_bus_create();
    pci_bus_create();
    return 0;
}

s64 sub_2885C0()
{
  return -26;
}

s64 sub_2885C8(u64 a1, s64 a2, u64 a3, s64 a4)
{
  u64 _R0;
  u64 _R9;
  u64 _R11;
  volatile u32 *_R31;
  s64 v8;
  s64 v9;
  s64 v11;
  char v16;
  s64 v17;
  u32 *v18;
  s64 v21;
  s64 v22;
  s64 v23;
  s64 v24;
  s64 v25;
  u32 *v26;
  int v27;
  char v28;

  v8 = sub_232AA4();
  v9 = sub_233198((s64)(v8), (s64)(a2));
  _R31 = (u32 *)rsx_glue_object((u64)(0));
  slot_table__get((u64)(&v23), (u64)(_R31), (u64)(v9));
  v11 = v23;
  v26 = _R31;
  v28 = 1;
  _R9 = (__typeof__(_R9))__mfmsr();
  _R11 = _R9;
  v27 = _R9;
  while ( 1 )
  {
    _R0 = 1;
    __mtmsrd((u64)_R0);
    _R9 = (__typeof__(_R9))__swap32(_R31, _R0);
    if ( (u32)_R9 == 0 )
      break;
    __mtmsrd((u64)_R11);
    while ( *_R31 != 0 )
      ;
  }
  if ( v23 == 0 )
    goto LABEL_9;
  if ( a4 == 0 )
  {
    v24 = 0;
    auto_release_object__add_ref((u64)(v23));
    v24 = v11;
    v17 = slot_table__connect_0((u64)(_R31), (u64)(&v24), (u64)(a1), (u64)(a3));
    v21 = v24;
    if ( v24 == 0 )
      goto LABEL_10;
    goto LABEL_16;
  }
  if ( a4 == 1 )
  {
    v25 = 0;
    auto_release_object__add_ref((u64)(v23));
    v25 = v11;
    v17 = slot_table__connect_1((u64)(_R31), (u64)(&v25), (u64)(a1), (u64)(a3));
    v21 = v25;
    if ( v25 == 0 )
      goto LABEL_10;
LABEL_16:
    auto_release_object__release((u64)(v21));
    goto LABEL_10;
  }
  if ( a4 != 2 )
  {
LABEL_9:
    v17 = -6;
    goto LABEL_10;
  }
  auto_release_object__add_ref((u64)(v23));
  v22 = v11;
  v17 = slot_table__connect_global((s64)((s64)_R31), (u64 *)(&v22), (u64)(a1), (u64)(a3));
  if ( v22 != 0 )
    auto_release_object__release((u64)(v22));
LABEL_10:
  if ( v28 != 0 )
  {
    v18 = v26;
    _R9 = v27;
    __lwsync();
    *v18 = 0;
    __mtmsrd((u64)_R9);
  }
  if ( v11 != 0 )
    auto_release_object__release((u64)(v11));
  return v17;
}
