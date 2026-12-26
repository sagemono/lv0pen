#include "iosys_sb_flash.h"
#include "iosys_pci.h"
#include "iosys_ioif.h"
#include "iosys_storage.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

extern encdec_device *g_encdec_device;
extern starship *g_starship;

s64 sub_288430(s64 a1);

static inline u64 next_device_id(storage_manager *m)
{
    spin_lock::guard g(&m->m_devices_lock);
    return ++*(volatile s64 *)&m->m_vflash_id;
}

s64 *initialize_starship()
{
  u64 id = next_device_id(g_storage_manager);
  u64 kind = g_storage_manager->m_flash_ext_a == 1 ? 254 : 14;
  starship *s = (starship *)operator new(8528, std::nothrow);
  if (s == 0) {
    g_starship = 0;
    return 0;
  }
  starship__construct(s, (s64)g_storage_manager, id, (s64)g_encdec_device, kind);
  g_starship = s;
  iosys_mapped_region *r;
  u64 ea = 0;
  int rc = s->map_reserved(4096, &ea, &r, 12, 0xE000000000000000UL);
  if (rc != 0) {
    console_puts("cellos::iosys::storage::storage_device* initialize_starship()");
    console_puts(": create_dma_region failed: ");
    g_console.set_base(10);
    put_long(rc);
    console_puts("\n");
  }
  g_starship->connect_irq(ea);
  g_starship->activate();
  if ((int)starship__init_status(g_starship) != 0 && g_starship != 0)
    return (s64 *)g_starship;
  return 0;
}

s64 sub_288430(s64 a1)
{
  return sub_2887C0((s64)(a1));
}

void close_all_buses(u64 lpar)
{
  if (get_pci_bus() != 0)
    get_pci_bus()->close_all(lpar);
  if (get_pcie_bus() != 0)
    get_pcie_bus()->close_all(lpar);
  if (get_ioif() != 0)
    get_ioif()->close_all(lpar);
}
