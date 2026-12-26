#include "iosys_sb_flash.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

struct nor_region {
    u32 start;
    u32 sector_size;
    u32 n_sectors;
};
struct nor_chip_type {
    u16 id;
    u8 n_regions;
    u8 n_chips;
    u32 chip_size;
    u32 first_chip;
    char pad_c[0x4];
    u64 buffer_words;
    char pad_18[0x4];
    u32 bus_timing;
    u64 program_delay;
    nor_region regions[5];
    char pad_64[0x4];
};

extern char g_35e880[];

enum {
    NOR_UNLOCK1_ADDR = 0xAAA,
    NOR_UNLOCK2_ADDR = 0x554,
    NOR_CFI_ADDR = 0xAA,
    NOR_UNLOCK1 = 0xAAAA,
    NOR_UNLOCK2 = 0x5555,
    NOR_RESET = 0xF0F0,
    NOR_CFI_QUERY = 0x9898,
    NOR_AUTOSELECT = 0x9090,
    NOR_ERASE_SETUP = 0x8080,
    NOR_SECTOR_ERASE = 0x3030,
    NOR_WRITE_TO_BUFFER = 0x2525,
    NOR_PROGRAM_BUFFER = 0x2929,
    NOR_UNLOCK_BYPASS = 0x2020,
    NOR_PROGRAM = 0xA0A0,
    NOR_PPB_ENTRY = 0xE0E0,
    NOR_SECTOR_PROTECT = 0x5858
};

enum {
    NOR_OP_WRITE = 0x11,
    NOR_OP_ERASE = 0x12,
    NOR_OP_PROGRAM = 0x13
};
enum {
    NOR_STAGE_IDLE = 0,
    NOR_STAGE_START = 9,
    NOR_STAGE_NEXT_CHIP = 10,
    NOR_STAGE_CHIP = 11,
    NOR_STAGE_NEXT_SECTOR = 12,
    NOR_STAGE_ERASE = 13,
    NOR_STAGE_VERIFY_ERASE = 14,
    NOR_STAGE_PROGRAM = 15,
    NOR_STAGE_VERIFY_PROGRAM = 16
};

s64 memset(u64, u64, u64);

int nor_flash_probe_chip(nor_dev *nor, u64 chip, u32 *type);
enum nor_step { NOR_STEP_NONE, NOR_STEP_STARTED = 1, NOR_STEP_ERROR = 2, NOR_STEP_DONE = 4, NOR_STEP_WAIT = 6 };
nor_step nor_flash_verify_erased(nor_dev *nor, volatile starship_state *op, u64 *done);
bool nor_flash_sector_protected(nor_dev *nor, s64 chip, s64 offset);
s64 nor_flash_erase_sector(nor_dev *nor, volatile starship_state *op, s64 chip, u64 offset, s64 fill_offset, s64 dma_addr, s64 fill_size);
s64 nor_flash_erase_sector_for_write(nor_dev *nor, volatile starship_state *op, s64 chip, u64 offset, s64 data_offset, s64 dma_addr, u64 data_size);
s64 nor_flash_program_from_dma(nor_dev *nor, volatile starship_state *op, s64 chip, s64 sector, s64 offset, s64 dma_addr, s64 size);
s64 nor_flash_program_from_save(nor_dev *nor, volatile starship_state *op, s64 chip, s64 sector, s64 src, s64 size);
s64 nor_flash_verify_dma_program(nor_dev *nor, volatile starship_state *op, s64 unused3, s64 unused4);
s64 nor_flash_verify_saved_program(nor_dev *nor, volatile starship_state *op, s64 unused3, s64 unused4);
s64 nor_flash_program_stage(s64 nor, volatile starship_state *op);
s64 nor_flash_erase_stage(s64 nor, volatile starship_state *op);
s64 nor_flash_write_stage(s64 nor, volatile starship_state *op);

int nor_flash_get_size(nor_dev *nor, u64 *size)
{
  int type = nor->m_chip_type;
  int rc = -1;

  if ( type != -1 )
  {
    nor_chip_type *t = &((nor_chip_type *)g_35e880)[type];

    rc = 0;
    *size = (t->n_chips - t->first_chip) * t->chip_size;
  }
  return rc;
}

s64 nor_flash_chip_count(nor_dev *nor)
{
  return ((nor_chip_type *)g_35e880)[(int)nor->m_chip_type].n_chips;
}

int nor_flash_bus_timing(nor_dev *nor)
{
  int type = nor->m_chip_type;
  int rc = -1;

  if ( type != -1 )
    rc = ((nor_chip_type *)g_35e880)[type].bus_timing;
  return rc;
}

int nor_flash_probe_chip(nor_dev *nor, u64 chip, u32 *type)
{
  nor_chip_type *t = &((nor_chip_type *)g_35e880)[(int)nor->m_chip_type];
  u32 base = t->chip_size * (t->first_chip + chip);
  u64 chip_base = base;

  ss2_regs_write16(nor->m_ss2, chip_base, NOR_RESET);
  ss2_regs_write16(nor->m_ss2, (u32)(base + NOR_CFI_ADDR), NOR_CFI_QUERY);
  unsigned int q = ss2_regs_read16(nor->m_ss2, (u32)(base + 32));
  u16 r = ss2_regs_read16(nor->m_ss2, (u32)(base + 34));
  u16 y = ss2_regs_read16(nor->m_ss2, (u32)(base + 36));
  if ( q >> 8 == 'Q' && r >> 8 == 'R' && y >> 8 == 'Y' )
    nor->m_swapped = 1;
  else if ( q == 'Q' && r == 'R' && y == 'Y' )
    nor->m_swapped = 0;
  else
  {
    console_puts("Nor_flash Chip Not Found\n");
    return -1;
  }

  ss2_regs_write16(nor->m_ss2, chip_base, NOR_RESET);
  u64 unlock1 = (u32)(base + NOR_UNLOCK1_ADDR);
  u64 unlock2 = (u32)(base + NOR_UNLOCK2_ADDR);
  ss2_regs_write16(nor->m_ss2, unlock1, NOR_UNLOCK1);
  ss2_regs_write16(nor->m_ss2, unlock2, NOR_UNLOCK2);
  ss2_regs_write16(nor->m_ss2, unlock1, NOR_AUTOSELECT);
  ss2_regs_read16(nor->m_ss2, chip_base);
  ss2_regs_write16(nor->m_ss2, chip_base, NOR_RESET);
  ss2_regs_write16(nor->m_ss2, unlock1, NOR_UNLOCK1);
  ss2_regs_write16(nor->m_ss2, unlock2, NOR_UNLOCK2);
  ss2_regs_write16(nor->m_ss2, unlock1, NOR_AUTOSELECT);
  unsigned int id1 = ss2_regs_read16(nor->m_ss2, (u32)(base + 2));
  unsigned int id2 = ss2_regs_read16(nor->m_ss2, (u32)(base + 28));
  unsigned int id3 = ss2_regs_read16(nor->m_ss2, (u32)(base + 30));
  ss2_regs_write16(nor->m_ss2, chip_base, NOR_RESET);

  unsigned int maker, dev2, dev3;
  if ( nor->m_swapped != 0 )
  {
    maker = (u8)(id1 >> 8);
    dev2 = (u8)(id2 >> 8);
    dev3 = (u16)(((u16)id3 >> 8) | ((u16)id3 << 8));
  }
  else
  {
    maker = (u8)id1;
    dev2 = (u8)id2;
    dev3 = id3;
  }
  if ( maker == 0x7E )
  {
    if ( dev2 == 2 )
    {
      if ( (u8)dev3 == 1 )
      {
        nor->m_chip_type = 0;
        *type = 0;
        return 0;
      }
    }
    else if ( dev2 == 18 )
    {
      if ( (u8)dev3 == 0 )
      {
        nor->m_chip_type = 1;
        *type = 1;
        return 0;
      }
      if ( (u8)dev3 == 1 )
      {
        nor->m_chip_type = 2;
        *type = 2;
        return 0;
      }
    }
    else if ( dev2 == 33 )
    {
      if ( (u8)dev3 == 1 )
      {
        nor->m_chip_type = 4;
        *type = 4;
        return 0;
      }
    }
    else if ( dev2 == 6 )
    {
      if ( (u8)dev3 == 1 )
      {
        nor->m_chip_type = 5;
        *type = 5;
        return 0;
      }
    }
    else if ( dev2 == 102 && (u8)dev3 == 96 )
    {
      nor->m_chip_type = 6;
      *type = 6;
      return 0;
    }
  }
  console_puts("NOR but unknown\n");
  nor->m_chip_type = -1;
  *type = -1;
  return 0;
}

int nor_flash_identify(nor_dev *nor, u32 *type)
{
  nor_chip_type *types = (nor_chip_type *)g_35e880;
  int cur = nor->m_chip_type;

  for ( u64 chip = 0; chip < types[cur].n_chips; chip++ )
  {
    u32 probed;

    if ( (int)nor_flash_probe_chip(nor, chip, &probed) != 0 )
      return -1;
    if ( chip == 0 )
      nor->m_chip_type = probed;
    else if ( nor->m_chip_type != probed )
      return -1;
    cur = nor->m_chip_type;
  }
  *type = cur;
  return 0;
}

nor_step nor_flash_verify_erased(nor_dev *nor, volatile starship_state *op, u64 *done)
{
  s64 table;
  u64 chip;
  s64 type;
  int base;
  void *console;
  u16 data;
  nor_step rc;

  table = ((u64)g_35e880);
  chip = op->m_nor_chip;
  type = (int)nor->m_chip_type;
  done[3] = 0;
  done[2] = 0;
  done[1] = 0;
  done[0] = 0;
  base = *(u32 *)(104 * type + table + 4) * (chip + *(u32 *)(104 * type + table + 8));
  while ( (u16)ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_sector) != 0xFFFF
       && ((u16)ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_sector)
         & (nor->m_swapped ? 0x2000 : 0x20)) == 0 )
    ;
  if ( (u16)ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_sector) == 0xFFFF )
  {
    *done = op->m_nor_chip;
    done[1] = op->m_nor_sector;
    done[2] = op->m_nor_save;
    done[3] = op->m_nor_sector_size;
    rc = NOR_STEP_DONE;
  }
  else
  {
    console_puts("NOR flash erase data verify failed...\n");
    console_puts("rom address: 0x");
    console = ((void *)((u64)&g_console));
    g_console.set_base(16);
    put_long((long)op->m_nor_sector);
    console_puts(" data: 0x");
    g_console.set_base(16);
    data = ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_sector);
    put_long((long)data);
    console_puts("\n");
    op->m_nor_error = 5;
    rc = NOR_STEP_ERROR;
  }
  return rc;
}

bool nor_flash_sector_protected(nor_dev *nor, s64 chip, s64 offset)
{
  s32 type;
  int offset32;
  s64 info;
  s64 chip_no;
  s64 base;
  BOOL is_protected;
  void *unlock_addr;
  u64 bank;
  unsigned int bank_base;
  s64 unlock1;
  s64 unlock2;
  int status;
  s64 unlock1_;
  unsigned int base_;

  type = nor->m_chip_type;
  offset32 = offset;
  info = 104LL * type + ((u64)g_35e880);
  chip_no = chip + *(unsigned int *)(info + 8);
  base = *(unsigned int *)(info + 4) * chip_no;
  if ( type == 4 || type == 6 )
  {
    unlock1_ = (unsigned int)(base + NOR_UNLOCK1_ADDR);
    base_ = *(u32 *)(info + 4) * chip_no;
    ss2_regs_write16(nor->m_ss2, unlock1_, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, base_ + NOR_UNLOCK2_ADDR, NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, unlock1_, NOR_PPB_ENTRY);
    LODWORD(unlock1_) = (u16)ss2_regs_read16(nor->m_ss2, base_ + offset32);
    ss2_regs_write16(nor->m_ss2, base_, NOR_AUTOSELECT);
    ss2_regs_write16(nor->m_ss2, base_, 0);
    return (((unsigned int)unlock1_ & (__ROL4__(__ROR4__((nor->m_swapped - 1) >> 31, 8) & 0x1FFFFFF, 8) + 256)) - 1) >> 31;
  }
  else if ( type == 5 )
  {
    LODWORD(unlock_addr) = 0xAAA;
    bank = (u64)(base + offset) >> 20;
    if ( bank != 0 )
    {
      LODWORD(unlock_addr) = 0x100AAA;
      if ( bank > 3 )
      {
        unlock_addr = ((u8 *)0x400AAA);
        if ( bank > 6 )
        {
          LODWORD(unlock_addr) = 0x700AAA;
          if ( bank != 7 )
          {
            LODWORD(unlock_addr) = 0x800AAA;
            if ( bank != 8 )
            {
              LODWORD(unlock_addr) = 0x900AAA;
              if ( bank > 0xB )
              {
                LODWORD(unlock_addr) = 0xC00AAA;
                if ( bank > 0xE )
                  LODWORD(unlock_addr) = 0xF00AAA;
              }
            }
          }
        }
      }
    }
    bank_base = *(u32 *)(info + 4) * chip_no;
    unlock1 = (unsigned int)(base + NOR_UNLOCK1_ADDR);
    unlock2 = (unsigned int)(base + NOR_UNLOCK2_ADDR);
    ss2_regs_write16(nor->m_ss2, unlock1, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, unlock2, NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, (unsigned int)unlock_addr, NOR_SECTOR_PROTECT);
    status = (u16)ss2_regs_read16(nor->m_ss2, bank_base + offset32);
    ss2_regs_write16(nor->m_ss2, unlock1, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, unlock2, NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, unlock1, NOR_AUTOSELECT);
    ss2_regs_write16(nor->m_ss2, bank_base, 0);
    LOBYTE(is_protected) = ((__ROL4__(__ROR4__((nor->m_swapped - 1) >> 31, 8) & 0x1FFFFFF, 8) + 256) & status) > 0;
  }
  else
  {
    LOBYTE(is_protected) = 0;
  }
  return is_protected;
}

s64 nor_flash_erase_sector(nor_dev *nor, volatile starship_state *op, s64 chip, u64 offset, s64 fill_offset, s64 dma_addr, s64 fill_size)
{
  s64 table;
  s64 type;
  u64 save_buf;
  s64 info;
  unsigned int chip_size;
  unsigned int first_chip;
  s64 n;
  unsigned int *region;
  u64 start;
  u64 sector_size;
  s64 n_sectors;
  char rc;
  s64 base;
  u64 ss2;
  s64 window;
  s64 unlock1;

  table = ((u64)g_35e880);
  type = (int)nor->m_chip_type;
  save_buf = *(u64 *)(nor->m_ss2 + 120);
  op->m_nor_chip = chip;
  op->m_nor_sector = offset;
  info = 104 * type + table;
  chip_size = *(u32 *)(info + 4);
  first_chip = *(u32 *)(info + 8);
  if ( *(u8 *)(info + 2) != 0 )
  {
    n = *(u8 *)(info + 2);
    region = (unsigned int *)(info + 40);
    while ( 1 )
    {
      start = *region;
      sector_size = region[1];
      n_sectors = region[2];
      region += 3;
      if ( offset >= start && start + sector_size * n_sectors > offset )
        break;
      if ( --n == 0 )
        goto LABEL_6;
    }
  }
  else
  {
LABEL_6:
    sector_size = 0;
  }
  op->m_nor_sector_size = sector_size;
  if ( nor_flash_sector_protected((nor_dev *)nor, chip, op->m_nor_sector) )
  {
    console_puts("NOR flash is protected. addr :");
    g_console.set_base(16);
    put_long((long)op->m_nor_sector);
    console_puts("\n");
    rc = 2;
    op->m_nor_error = 1;
  }
  else
  {
    base = chip_size * (chip + first_chip);
    if ( op->m_nor_sector_size == fill_size )
    {
      op->m_nor_save = 0;
    }
    else
    {
      ss2 = nor->m_ss2;
      op->m_nor_save = save_buf;
      window = ss2_regs_address(ss2);
      (s64)memcpy_stub((void *)save_buf, (const void *)(window + base + op->m_nor_sector), op->m_nor_sector_size);
      memset((u64)(save_buf + fill_offset), (u64)255, (u64)fill_size);
    }
    ss2_regs_write16(nor->m_ss2, (unsigned int)base, NOR_RESET);
    unlock1 = (unsigned int)(base + NOR_UNLOCK1_ADDR);
    ss2_regs_write16(nor->m_ss2, unlock1, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, (unsigned int)(base + NOR_UNLOCK2_ADDR), NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, unlock1, NOR_ERASE_SETUP);
    ss2_regs_write16(nor->m_ss2, unlock1, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, (unsigned int)(base + NOR_UNLOCK2_ADDR), NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, (unsigned int)(base + HIDWORD(op->m_nor_sector)), NOR_SECTOR_ERASE);
    rc = 1;
  }
  return rc & 3;
}

s64 nor_flash_erase_sector_for_write(nor_dev *nor, volatile starship_state *op, s64 chip, u64 offset, s64 data_offset, s64 dma_addr, u64 data_size)
{
  s64 table;
  s64 type;
  u64 save_buf;
  s64 info;
  unsigned int chip_size;
  unsigned int first_chip;
  s64 n;
  unsigned int *region;
  u64 start;
  u64 sector_size;
  s64 n_sectors;
  char rc;
  u64 left;
  s64 base;
  s64 window;
  u64 chunk;
  u64 dst;
  int v36;
  s64 v37;
  s64 v38;
  s64 src;
  u64 src_size;

  table = ((u64)g_35e880);
  type = (int)nor->m_chip_type;
  save_buf = *(u64 *)(nor->m_ss2 + 120);
  op->m_nor_chip = chip;
  op->m_nor_sector = offset;
  info = 104 * type + table;
  chip_size = *(u32 *)(info + 4);
  first_chip = *(u32 *)(info + 8);
  if ( *(u8 *)(info + 2) != 0 )
  {
    n = *(u8 *)(info + 2);
    region = (unsigned int *)(info + 40);
    while ( 1 )
    {
      start = *region;
      sector_size = region[1];
      n_sectors = region[2];
      region += 3;
      if ( offset >= start && start + sector_size * n_sectors > offset )
        break;
      if ( --n == 0 )
        goto LABEL_6;
    }
  }
  else
  {
LABEL_6:
    sector_size = 0;
  }
  op->m_nor_sector_size = sector_size;
  if ( nor_flash_sector_protected((nor_dev *)nor, chip, op->m_nor_sector) )
  {
    console_puts("NOR flash is protected. addr:");
    g_console.set_base(16);
    put_long((long)op->m_nor_sector);
    console_puts("\n");
    rc = 2;
    op->m_nor_error = 1;
  }
  else if ( (unsigned int)trans_sb_addr_to_phy_addr((ss2_regs *)nor->m_ss2, (u64)dma_addr, *(u64 *)(nor->m_op + 2480), (u64 *)(&src), (u64 *)(&src_size)) != 0 )
  {
LABEL_11:
    console_puts("NOR flash buffer addr Translate fail\n");
    rc = 2;
    op->m_nor_error = 2;
  }
  else
  {
    op->m_nor_save = save_buf;
    left = op->m_nor_sector_size;
    base = chip_size * (chip + first_chip);
    if ( left != data_size )
    {
      left = data_size;
      window = ss2_regs_address(nor->m_ss2);
      (s64)memcpy_stub((void *)save_buf, (const void *)(window + base + op->m_nor_sector), op->m_nor_sector_size);
    }
    if ( left != 0 )
    {
      while ( 1 )
      {
        chunk = src_size;
        dst = save_buf + data_offset;
        if ( src_size >= left )
          break;
        data_offset += src_size;
        (s64)memcpy_stub((void *)dst, (const void *)src, src_size);
        left -= chunk;
        if ( left == 0 )
          goto LABEL_17;
        if ( (unsigned int)trans_sb_addr_to_phy_addr((ss2_regs *)nor->m_ss2, (u64)(dma_addr + data_offset), *(u64 *)(nor->m_op + 2480), (u64 *)(&src), (u64 *)(&src_size)) != 0 )
          goto LABEL_11;
      }
      (s64)memcpy_stub((void *)(save_buf + data_offset), (const void *)src, left);
    }
LABEL_17:
    ss2_regs_write16(nor->m_ss2, (unsigned int)base, NOR_RESET);
    v36 = base;
    v37 = (unsigned int)(base + NOR_UNLOCK1_ADDR);
    v38 = (unsigned int)(base + NOR_UNLOCK2_ADDR);
    ss2_regs_write16(nor->m_ss2, v37, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, v38, NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, v37, NOR_ERASE_SETUP);
    ss2_regs_write16(nor->m_ss2, v37, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, v38, NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, (unsigned int)(v36 + HIDWORD(op->m_nor_sector)), NOR_SECTOR_ERASE);
    rc = 1;
  }
  return rc & 3;
}

s64 nor_flash_program_from_dma(nor_dev *nor, volatile starship_state *op, s64 chip, s64 sector, s64 offset, s64 dma_addr, s64 size)
{
  u64 tb;
  s64 table;
  int chip_index;
  s64 info;
  u64 buffer_words;
  int chip_size;
  int first_chip;
  char rc;
  int base;
  unsigned int i;
  s64 word;
  s64 slot_index;
  s64 byte_offset;
  u64 ss2;
  char *slot;
  int flash_data;
  u16 word_count;
  unsigned int n;
  unsigned int dst_word;
  s64 src_word;
  int write_data;
  unsigned int word_base;
  int flash_word;
  s64 bypass_info;
  unsigned int bypass_base;
  u16 *src;
  u64 src_size[2];

  table = ((u64)g_35e880);
  chip_index = chip;
  info = 104LL * (int)nor->m_chip_type + table;
  buffer_words = *(u64 *)(info + 16);
  op->m_nor_done = 0;
  op->m_nor_size = size;
  op->m_nor_src = dma_addr;
  op->m_nor_sector_addr = sector;
  op->m_nor_addr = sector + offset;
  *(u64 *)&op->m_nor_prog_chip = chip;
  chip_size = *(u32 *)(info + 4);
  first_chip = *(u32 *)(info + 8);
  if ( op->m_nor_done >= op->m_nor_size || dma_addr == 0 )
  {
    rc = 4;
    return rc & 7;
  }
  if ( !nor_flash_sector_protected((nor_dev *)nor, chip, op->m_nor_sector_addr) )
  {
    if ( (unsigned int)trans_sb_addr_to_phy_addr((ss2_regs *)nor->m_ss2, (u64)op->m_nor_src, *(u64 *)(nor->m_op + 2480), (u64 *)(&src), (u64 *)src_size) != 0 )
    {
      console_puts("NOR flash buffer addr Translate fail\n");
      rc = 2;
      op->m_nor_error = 2;
    }
    else
    {
      if ( buffer_words != 0 )
      {
        base = chip_size * (chip_index + first_chip);
        i = 0;
        word = 0;
        slot_index = 0;
        do
        {
          byte_offset = 2 * word;
          ss2 = nor->m_ss2;
          ++i;
          slot = (char *)op + 2 * slot_index;
          *((u16 *)slot + 1328) = src[word];
          flash_data = (u16)ss2_regs_read16(ss2, base + (unsigned int)op->m_nor_addr + 2 * (u32)word);
          slot_index = i;
          word = i;
          if ( flash_data != 0xFFFF && ((flash_data ^ *((u16 *)slot + 1328)) & *((u16 *)slot + 1328)) != 0 )
          {
            console_puts("NOR flash : Writing to the bit which has not been erased.\n");
            console_puts("Sector offset :");
            g_console.set_base(16);
            put_long((long)(offset + byte_offset));
            console_puts(" flash_data: 0x");
            put_long((long)((u16)flash_data));
            console_puts(" write_data: 0x");
            write_data = *((u16 *)slot + 1328);
            goto LABEL_22;
          }
        }
        while ( buffer_words > i );
        ss2_regs_write16(nor->m_ss2, (unsigned int)(base + NOR_UNLOCK1_ADDR), NOR_UNLOCK1);
        ss2_regs_write16(nor->m_ss2, (unsigned int)(base + NOR_UNLOCK2_ADDR), NOR_UNLOCK2);
        ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_addr, NOR_WRITE_TO_BUFFER);
        word_count = (((u16)buffer_words - 1) << 8) | ((u16)(buffer_words - 1) >> 8);
        if ( nor->m_swapped == 0 )
          word_count = buffer_words - 1;
        n = 0;
        ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_sector_addr, word_count);
        dst_word = 0;
        src_word = 0;
        do
        {
          ++n;
          ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_addr + 2 * dst_word, *(u16 *)&op->pad_a5c[2 * src_word + 4]);
          src_word = n;
          dst_word = n;
        }
        while ( buffer_words > n );
        ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_sector_addr, NOR_PROGRAM_BUFFER);
      }
      else
      {
        word_base = chip_size * (chip_index + first_chip);
        flash_word = (u16)ss2_regs_read16(nor->m_ss2, word_base + (unsigned int)op->m_nor_addr);
        op->m_nor_word = *src;
        if ( flash_word != 0xFFFF && ((flash_word ^ op->m_nor_word) & op->m_nor_word) != 0 )
        {
          console_puts("NOR flash: Writing to the bit which has not been erased.\n");
          console_puts("Sector offset :");
          g_console.set_base(16);
          put_long((long)offset);
          console_puts(" flash_data: 0x");
          put_long((long)((u16)flash_word));
          console_puts(" write_data: 0x");
          write_data = op->m_nor_word;
LABEL_22:
          put_long((long)write_data);
          console_puts("\n");
          rc = 2;
          op->m_nor_error = 6;
          return rc & 7;
        }
        bypass_info = 104LL * (int)nor->m_chip_type + table;
        bypass_base = *(u32 *)(bypass_info + 4) * (op->m_nor_prog_chip + *(u32 *)(bypass_info + 8));
        ss2_regs_write16(nor->m_ss2, bypass_base + NOR_UNLOCK1_ADDR, NOR_UNLOCK1);
        ss2_regs_write16(nor->m_ss2, bypass_base + NOR_UNLOCK2_ADDR, NOR_UNLOCK2);
        ss2_regs_write16(nor->m_ss2, bypass_base + NOR_UNLOCK1_ADDR, NOR_UNLOCK_BYPASS);
        ss2_regs_write16(nor->m_ss2, word_base, NOR_PROGRAM);
        ss2_regs_write16(nor->m_ss2, word_base + (unsigned int)op->m_nor_addr, op->m_nor_word);
      }
      do
        tb = (__typeof__(tb))__mftb();
      while ( (u32)tb == 0 );
      rc = 1;
      op->m_nor_started_tb = tb;
    }
    return rc & 7;
  }
  console_puts("NOR flash is protected. addr : ");
  g_console.set_base(16);
  put_long((long)op->m_nor_sector_addr);
  console_puts("\n");
  op->m_nor_error = 1;
  return 2;
}

s64 nor_flash_program_from_save(nor_dev *nor, volatile starship_state *op, s64 chip, s64 sector, s64 src, s64 size)
{
  u64 tb;
  s32 type;
  s64 table;
  s64 info;
  u64 buffer_words;
  int chip_size;
  int first_chip;
  unsigned int word_base;
  u64 ss2_;
  unsigned int bypass_base;
  int base;
  u16 word_count;
  unsigned int n;
  s64 word;
  s64 slot_index;
  s64 byte_offset;
  u64 ss2;
  char *slot;

  type = nor->m_chip_type;
  table = ((u64)g_35e880);
  info = 104LL * type + table;
  buffer_words = *(u64 *)(info + 16);
  op->m_nor_done = 0;
  op->m_nor_size = size;
  op->m_nor_src = src;
  op->m_nor_sector_addr = sector;
  chip_size = *(u32 *)(info + 4);
  op->m_nor_addr = op->m_nor_sector_addr;
  *(u64 *)&op->m_nor_prog_chip = chip;
  first_chip = *(u32 *)(info + 8);
  if ( op->m_nor_done >= op->m_nor_size || src == 0 )
    return 4;
  if ( buffer_words != 0 )
  {
    base = chip_size * (chip + first_chip);
    ss2_regs_write16(nor->m_ss2, (unsigned int)(base + NOR_UNLOCK1_ADDR), NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, (unsigned int)(base + NOR_UNLOCK2_ADDR), NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_addr, NOR_WRITE_TO_BUFFER);
    word_count = (((u16)buffer_words - 1) << 8) | ((u16)(buffer_words - 1) >> 8);
    if ( nor->m_swapped == 0 )
      word_count = buffer_words - 1;
    n = 0;
    ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_sector_addr, word_count);
    word = 0;
    slot_index = 0;
    do
    {
      byte_offset = 2 * word;
      ss2 = nor->m_ss2;
      ++n;
      slot = (char *)op + 2 * slot_index;
      *((u16 *)slot + 1328) = *(u16 *)(op->m_nor_src + byte_offset);
      ss2_regs_write16(ss2, base + (unsigned int)op->m_nor_addr + (unsigned int)byte_offset, *((u16 *)slot + 1328));
      slot_index = n;
      word = n;
    }
    while ( buffer_words > n );
    ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_sector_addr, NOR_PROGRAM_BUFFER);
  }
  else
  {
    word_base = chip_size * (chip + first_chip);
    ss2_ = nor->m_ss2;
    op->m_nor_word = *(u16 *)op->m_nor_src;
    bypass_base = *(u32 *)(104LL * type + table + 4) * (op->m_nor_prog_chip + *(u32 *)(104LL * type + table + 8));
    ss2_regs_write16(ss2_, bypass_base + NOR_UNLOCK1_ADDR, NOR_UNLOCK1);
    ss2_regs_write16(nor->m_ss2, bypass_base + NOR_UNLOCK2_ADDR, NOR_UNLOCK2);
    ss2_regs_write16(nor->m_ss2, bypass_base + NOR_UNLOCK1_ADDR, NOR_UNLOCK_BYPASS);
    ss2_regs_write16(nor->m_ss2, word_base, NOR_PROGRAM);
    ss2_regs_write16(nor->m_ss2, word_base + HIDWORD(op->m_nor_addr), op->m_nor_word);
  }
  do
    tb = (__typeof__(tb))__mftb();
  while ( (u32)tb == 0 );
  op->m_nor_started_tb = tb;
  return 1;
}

s64 nor_flash_verify_dma_program(nor_dev *nor, volatile starship_state *op, s64 unused3, s64 unused4)
{
  u64 tb;
  u64 now;
  s64 table;
  s32 type;
  s64 chip;
  s64 info_offset;
  int chip_size;
  int first_chip;
  u64 buffer_words;
  u64 program_delay;
  unsigned int base;
  s64 buffer_bytes;
  char *last_slot;
  int last_offset;
  unsigned int base_less2;
  char timed_out;
  char aborted;
  int status;
  bool not_timed_out;
  bool not_aborted;
  int swapped;
  unsigned int n;
  s64 word;
  s64 slot_index;
  s64 byte_offset;
  char *slot;
  int flash_data;
  void *console;
  const char *nl;
  char rc;
  bool timed_out_word;
  u16 data;
  int flash_word;
  s64 v47;
  s64 v48;
  u64 elapsed;
  u64 ss2;
  s64 v56;
  s64 v57;
  s64 v67;
  u16 *v68;
  s64 v69;
  s64 v70;
  char *v71;
  u16 v72;
  unsigned int v73;
  u16 v74;
  unsigned int v75;
  unsigned int v76;
  s64 v77;
  unsigned int v79;
  s64 v80;
  s64 v81;
  s64 v82;
  u64 v83;
  char *v84;
  int v85;
  int v92;
  s64 v99;
  s64 v100;
  u16 *src;
  u64 src_size[4];

  table = ((u64)g_35e880);
  type = nor->m_chip_type;
  chip = *(u64 *)&op->m_nor_prog_chip;
  info_offset = 104LL * type;
  chip_size = *(u32 *)(info_offset + table + 4);
  first_chip = *(u32 *)(info_offset + table + 8);
  buffer_words = *(u64 *)(info_offset + table + 16);
  if ( type != -1 )
  {
    program_delay = *(u64 *)(info_offset + table + 32);
    if ( program_delay != 0 )
    {
      do
        now = (__typeof__(now))__mftb();
      while ( (u32)now == 0 );
      elapsed = (now - op->m_nor_started_tb) / op->m_tb_per_usec;
      if ( elapsed < program_delay )
      {
        ss2 = nor->m_ss2;
        op->m_nor_waiting = 1;
        ss2_rearm_nor_timeout((ss2_regs *)ss2, program_delay - elapsed);
        rc = 6;
        return rc & 7;
      }
    }
  }
  base = chip_size * (chip + first_chip);
  if ( buffer_words != 0 )
  {
    buffer_bytes = 2 * buffer_words;
    last_slot = (char *)op + 2 * buffer_words - 2;
    last_offset = 2 * buffer_words;
    base_less2 = base - 2;
    timed_out = 0;
    aborted = 0;
LABEL_5:
    status = (u16)ss2_regs_read16(nor->m_ss2, base_less2 + last_offset + (unsigned int)op->m_nor_addr);
    not_timed_out = timed_out == 0;
    not_aborted = aborted == 0;
    if ( *((u16 *)last_slot + 1328) == status )
    {
LABEL_11:
      n = 0;
      word = 0;
      slot_index = 0;
      do
      {
        byte_offset = 2 * word;
        ++n;
        slot = (char *)op + 2 * slot_index;
        flash_data = (u16)ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_addr + 2 * (u32)word);
        slot_index = n;
        word = n;
        if ( flash_data != *((u16 *)slot + 1328) )
        {
          console_puts("NOR data verify failed...\n");
          console_puts("  write data:");
          console = ((void *)((u64)&g_console));
          g_console.set_base(16);
          put_long((long)(*((u16 *)slot + 1328)));
          nl = "\n";
          console_puts((const char *)nl);
          console_puts("  addr:");
          g_console.set_base(16);
          put_long((long)(byte_offset + op->m_nor_addr));
          console_puts((const char *)nl);
          console_puts("  data:");
          g_console.set_base(16);
          put_long((long)flash_data);
          console_puts((const char *)nl);
          rc = 2;
          op->m_nor_error = 5;
          return rc & 7;
        }
      }
      while ( buffer_words > n );
      op->m_nor_done += buffer_bytes;
      op->m_nor_src += buffer_bytes;
      op->m_nor_addr += buffer_bytes;
LABEL_20:
      if ( op->m_nor_done >= op->m_nor_size )
      {
        if ( buffer_words == 0 )
        {
          v47 = 104LL * (int)nor->m_chip_type + table;
          v48 = *(u32 *)(v47 + 4) * (op->m_nor_prog_chip + *(u32 *)(v47 + 8));
          ss2_regs_write16(nor->m_ss2, v48, NOR_AUTOSELECT);
          ss2_regs_write16(nor->m_ss2, v48, 0);
        }
        rc = 4;
        return rc & 7;
      }
      if ( (unsigned int)trans_sb_addr_to_phy_addr((ss2_regs *)nor->m_ss2, (u64)op->m_nor_src, *(u64 *)(nor->m_op + 2480), (u64 *)(&src), (u64 *)src_size) != 0 )
      {
        console_puts("NOR flash buffer addr Translate fail\n");
        rc = 2;
        op->m_nor_error = 2;
        return rc & 7;
      }
      if ( buffer_words != 0 )
      {
        if ( op->m_nor_op == 19 )
        {
          v73 = base;
          v79 = 0;
          v80 = 0;
          v81 = 0;
          while ( 1 )
          {
            v82 = 2 * v80;
            v83 = nor->m_ss2;
            ++v79;
            v84 = (char *)op + 2 * v81;
            *((u16 *)v84 + 1328) = src[v80];
            v85 = (u16)ss2_regs_read16(v83, base + (unsigned int)op->m_nor_addr + 2 * (u32)v80);
            v81 = v79;
            v80 = v79;
            if ( v85 != 0xFFFF && ((*((u16 *)v84 + 1328) ^ v85) & *((u16 *)v84 + 1328)) != 0 )
              break;
            if ( buffer_words <= v79 )
              goto LABEL_41;
          }
          console_puts("NOR flash : Writing to the bit which has not been erased.\n");
          console_puts("Sector offset :");
          g_console.set_base(16);
          put_long((long)(v82 + op->m_nor_addr - op->m_nor_sector_addr));
          console_puts(" flash_data: 0x");
          put_long((long)v85);
          console_puts(" write_data: 0x");
          put_long((long)(*((u16 *)v84 + 1328)));
          console_puts("\n");
          rc = 2;
          op->m_nor_error = 6;
          return rc & 7;
        }
        v67 = 0;
        v68 = src;
        v69 = 0;
        v70 = 0;
        do
        {
          ++v67;
          v71 = (char *)op + 2 * v70;
          v70 = (unsigned int)v67;
          v72 = v68[v69];
          v69 = (unsigned int)v67;
          *((u16 *)v71 + 1328) = v72;
        }
        while ( buffer_words > (unsigned int)v67 );
        v73 = base;
LABEL_41:
        ss2_regs_write16(nor->m_ss2, v73 + NOR_UNLOCK1_ADDR, NOR_UNLOCK1);
        ss2_regs_write16(nor->m_ss2, v73 + NOR_UNLOCK2_ADDR, NOR_UNLOCK2);
        ss2_regs_write16(nor->m_ss2, v73 + (unsigned int)op->m_nor_addr, NOR_WRITE_TO_BUFFER);
        v74 = (((u16)buffer_words - 1) << 8) | ((u16)(buffer_words - 1) >> 8);
        if ( nor->m_swapped == 0 )
          v74 = buffer_words - 1;
        v75 = 0;
        ss2_regs_write16(nor->m_ss2, v73 + (unsigned int)op->m_nor_sector_addr, v74);
        v76 = 0;
        v77 = 0;
        do
        {
          ++v75;
          ss2_regs_write16(nor->m_ss2, v73 + (unsigned int)op->m_nor_addr + 2 * v76, *(u16 *)&op->pad_a5c[2 * v77 + 4]);
          v77 = v75;
          v76 = v75;
        }
        while ( buffer_words > v75 );
        ss2_regs_write16(nor->m_ss2, v73 + (unsigned int)op->m_nor_sector_addr, NOR_PROGRAM_BUFFER);
      }
      else
      {
        op->m_nor_word = *src;
        if ( op->m_nor_op == 19 )
        {
          v92 = (u16)ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_addr);
          if ( v92 != 0xFFFF && ((op->m_nor_word ^ v92) & op->m_nor_word) != 0 )
          {
            console_puts("NOR flash: Writing to the bit which has not been erased.\n");
            console_puts("Sector offset :");
            g_console.set_base(16);
            put_long((long)(op->m_nor_addr - op->m_nor_sector_addr));
            console_puts(" flash_data: 0x");
            put_long((long)v92);
            console_puts(" write_data: 0x");
            put_long((long)op->m_nor_word);
            console_puts("\n");
            v99 = 104LL * (int)nor->m_chip_type + table;
            v100 = *(u32 *)(v99 + 4) * (op->m_nor_prog_chip + *(u32 *)(v99 + 8));
            ss2_regs_write16(nor->m_ss2, v100, NOR_AUTOSELECT);
            ss2_regs_write16(nor->m_ss2, v100, 0);
            rc = 2;
            op->m_nor_error = 6;
            return rc & 7;
          }
        }
        ss2_regs_write16(nor->m_ss2, base, NOR_PROGRAM);
        ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_addr, op->m_nor_word);
      }
      do
        tb = (__typeof__(tb))__mftb();
      while ( (u32)tb == 0 );
      rc = 1;
      op->m_nor_started_tb = tb;
      return rc & 7;
    }
    while ( 1 )
    {
      if ( !not_timed_out )
      {
        console_puts("NOR flash is corrupted, data:");
        g_console.set_base(16);
        put_long((long)status);
        console_puts(" expect:");
        put_long((long)(*((u16 *)last_slot + 1328)));
        console_puts(" addr:");
        put_long((long)op->m_nor_addr);
        console_puts(" buf_num:");
        put_long((long)buffer_words);
        console_puts("\n");
        rc = 2;
        op->m_nor_error = 3;
        return rc & 7;
      }
      if ( !not_aborted )
        break;
      swapped = nor->m_swapped;
      if ( ((((-swapped >> 31) & 0x1FE0) + 32) & status) != 0 )
      {
        timed_out = 1;
        goto LABEL_5;
      }
      if ( (((((swapped - 1) >> 31) & 0xFFFFFE02) + 512) & status) == 0 )
        goto LABEL_5;
      aborted = 1;
      status = (u16)ss2_regs_read16(nor->m_ss2, base_less2 + last_offset + (unsigned int)op->m_nor_addr);
      not_timed_out = timed_out == 0;
      not_aborted = false;
      if ( *((u16 *)last_slot + 1328) == status )
        goto LABEL_11;
    }
    console_puts("NOR write to buffer was aborted.. data:");
    g_console.set_base(16);
    put_long((long)status);
    console_puts(" expect:");
    put_long((long)(*((u16 *)last_slot + 1328)));
    console_puts("\n");
    rc = 2;
    op->m_nor_error = 4;
  }
  else
  {
    for ( timed_out_word = false; ; timed_out_word = ((nor->m_swapped ? 0x2000 : 0x20) & data) != 0 )
    {
      data = ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_addr);
      flash_word = data;
      if ( op->m_nor_word == data )
      {
        op->m_nor_done += 2LL;
        op->m_nor_src += 2LL;
        op->m_nor_addr += 2LL;
        goto LABEL_20;
      }
      if ( timed_out_word )
        break;
    }
    console_puts("NOR is corrupted, data:");
    g_console.set_base(16);
    put_long((long)flash_word);
    console_puts(" expect:");
    put_long((long)op->m_nor_word);
    console_puts(" addr:");
    put_long((long)op->m_nor_addr);
    console_puts("\n");
    v56 = 104LL * (int)nor->m_chip_type + table;
    v57 = *(u32 *)(v56 + 4) * (op->m_nor_prog_chip + *(u32 *)(v56 + 8));
    ss2_regs_write16(nor->m_ss2, v57, NOR_AUTOSELECT);
    ss2_regs_write16(nor->m_ss2, v57, 0);
    rc = 2;
    op->m_nor_error = 3;
  }
  return rc & 7;
}

s64 nor_flash_verify_saved_program(nor_dev *nor, volatile starship_state *op, s64 unused3, s64 unused4)
{
  u64 tb;
  u64 now;
  s64 table;
  s32 type;
  s64 chip;
  s64 info_offset;
  int chip_size;
  int first_chip;
  u64 buffer_words;
  u64 program_delay;
  unsigned int base;
  s64 buffer_bytes;
  char *last_slot;
  int last_offset;
  unsigned int base_less2;
  char timed_out;
  char aborted;
  int status;
  bool not_timed_out;
  bool not_aborted;
  int swapped;
  unsigned int n;
  s64 word;
  s64 slot_index;
  s64 byte_offset;
  char *slot;
  int flash_data;
  void *console;
  const char *nl;
  char rc;
  bool timed_out_word;
  u16 data;
  int flash_word;
  s64 v47;
  s64 v48;
  u64 elapsed;
  u64 ss2;
  s64 v56;
  s64 v57;
  s64 v66;
  s64 v67;
  s64 v68;
  char *v69;
  s16 v70;
  unsigned int v71;
  u16 v72;
  unsigned int v73;
  unsigned int v74;
  s64 v75;
  unsigned int v77;
  s64 v78;
  s64 v79;
  u64 v80;
  char *v81;
  int v82;
  int v89;
  s64 v96;
  s64 v97;

  table = ((u64)g_35e880);
  type = nor->m_chip_type;
  chip = *(u64 *)&op->m_nor_prog_chip;
  info_offset = 104LL * type;
  chip_size = *(u32 *)(info_offset + table + 4);
  first_chip = *(u32 *)(info_offset + table + 8);
  buffer_words = *(u64 *)(info_offset + table + 16);
  if ( type != -1 )
  {
    program_delay = *(u64 *)(info_offset + table + 32);
    if ( program_delay != 0 )
    {
      do
        now = (__typeof__(now))__mftb();
      while ( (u32)now == 0 );
      elapsed = (now - op->m_nor_started_tb) / op->m_tb_per_usec;
      if ( elapsed < program_delay )
      {
        ss2 = nor->m_ss2;
        op->m_nor_waiting = 1;
        ss2_rearm_nor_timeout((ss2_regs *)ss2, program_delay - elapsed);
        rc = 6;
        return rc & 7;
      }
    }
  }
  base = chip_size * (chip + first_chip);
  if ( buffer_words != 0 )
  {
    buffer_bytes = 2 * buffer_words;
    last_slot = (char *)op + 2 * buffer_words - 2;
    last_offset = 2 * buffer_words;
    base_less2 = base - 2;
    timed_out = 0;
    aborted = 0;
LABEL_5:
    status = (u16)ss2_regs_read16(nor->m_ss2, base_less2 + last_offset + (unsigned int)op->m_nor_addr);
    not_timed_out = timed_out == 0;
    not_aborted = aborted == 0;
    if ( *((u16 *)last_slot + 1328) == status )
    {
LABEL_11:
      n = 0;
      word = 0;
      slot_index = 0;
      do
      {
        byte_offset = 2 * word;
        ++n;
        slot = (char *)op + 2 * slot_index;
        flash_data = (u16)ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_addr + 2 * (u32)word);
        slot_index = n;
        word = n;
        if ( flash_data != *((u16 *)slot + 1328) )
        {
          console_puts("NOR data verify failed...\n");
          console_puts("  write data:");
          console = ((void *)((u64)&g_console));
          g_console.set_base(16);
          put_long((long)(*((u16 *)slot + 1328)));
          nl = "\n";
          console_puts((const char *)nl);
          console_puts("  addr:");
          g_console.set_base(16);
          put_long((long)(byte_offset + op->m_nor_addr));
          console_puts((const char *)nl);
          console_puts("  data:");
          g_console.set_base(16);
          put_long((long)flash_data);
          console_puts((const char *)nl);
          rc = 2;
          op->m_nor_error = 5;
          return rc & 7;
        }
      }
      while ( buffer_words > n );
      op->m_nor_done += buffer_bytes;
      op->m_nor_src += buffer_bytes;
      op->m_nor_addr += buffer_bytes;
LABEL_20:
      if ( op->m_nor_done >= op->m_nor_size )
      {
        if ( buffer_words == 0 )
        {
          v47 = 104LL * (int)nor->m_chip_type + table;
          v48 = *(u32 *)(v47 + 4) * (op->m_nor_prog_chip + *(u32 *)(v47 + 8));
          ss2_regs_write16(nor->m_ss2, v48, NOR_AUTOSELECT);
          ss2_regs_write16(nor->m_ss2, v48, 0);
        }
        rc = 4;
        return rc & 7;
      }
      if ( buffer_words != 0 )
      {
        v66 = 0;
        v67 = 0;
        v68 = 0;
        if ( op->m_nor_op == 19 )
        {
          v71 = base;
          v77 = 0;
          v78 = 0;
          while ( 1 )
          {
            v79 = 2 * v67;
            v80 = nor->m_ss2;
            ++v77;
            v81 = (char *)op + 2 * v78;
            *((u16 *)v81 + 1328) = *(u16 *)(op->m_nor_src + 2 * v67);
            v82 = (u16)ss2_regs_read16(v80, base + (unsigned int)op->m_nor_addr + 2 * (u32)v67);
            v78 = v77;
            v67 = v77;
            if ( v82 != 0xFFFF && ((*((u16 *)v81 + 1328) ^ v82) & *((u16 *)v81 + 1328)) != 0 )
              break;
            if ( buffer_words <= v77 )
              goto LABEL_38;
          }
          console_puts("NOR flash : Writing to the bit which has not been erased.\n");
          console_puts("Sector offset :");
          g_console.set_base(16);
          put_long((long)(v79 + op->m_nor_addr - op->m_nor_sector_addr));
          console_puts(" flash_data: 0x");
          put_long((long)v82);
          console_puts(" write_data: 0x");
          put_long((long)(*((u16 *)v81 + 1328)));
          console_puts("\n");
          rc = 2;
          op->m_nor_error = 6;
          return rc & 7;
        }
        do
        {
          ++v66;
          v69 = (char *)op + 2 * v68;
          v68 = (unsigned int)v66;
          v70 = *(u16 *)(op->m_nor_src + 2 * v67);
          v67 = (unsigned int)v66;
          *((u16 *)v69 + 1328) = v70;
        }
        while ( buffer_words > (unsigned int)v66 );
        v71 = base;
LABEL_38:
        ss2_regs_write16(nor->m_ss2, v71 + NOR_UNLOCK1_ADDR, NOR_UNLOCK1);
        ss2_regs_write16(nor->m_ss2, v71 + NOR_UNLOCK2_ADDR, NOR_UNLOCK2);
        ss2_regs_write16(nor->m_ss2, v71 + (unsigned int)op->m_nor_addr, NOR_WRITE_TO_BUFFER);
        v72 = (((u16)buffer_words - 1) << 8) | ((u16)(buffer_words - 1) >> 8);
        if ( nor->m_swapped == 0 )
          v72 = buffer_words - 1;
        v73 = 0;
        ss2_regs_write16(nor->m_ss2, v71 + (unsigned int)op->m_nor_sector_addr, v72);
        v74 = 0;
        v75 = 0;
        do
        {
          ++v73;
          ss2_regs_write16(nor->m_ss2, v71 + (unsigned int)op->m_nor_addr + 2 * v74, *(u16 *)&op->pad_a5c[2 * v75 + 4]);
          v75 = v73;
          v74 = v73;
        }
        while ( buffer_words > v73 );
        ss2_regs_write16(nor->m_ss2, v71 + (unsigned int)op->m_nor_sector_addr, NOR_PROGRAM_BUFFER);
      }
      else
      {
        op->m_nor_word = *(u16 *)op->m_nor_src;
        if ( op->m_nor_op == 19 )
        {
          v89 = (u16)ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_addr);
          if ( v89 != 0xFFFF && ((op->m_nor_word ^ v89) & op->m_nor_word) != 0 )
          {
            console_puts("NOR flash: Writing to the bit which has not been erased.\n");
            console_puts("Sector offset :");
            g_console.set_base(16);
            put_long((long)(op->m_nor_addr - op->m_nor_sector_addr));
            console_puts(" flash_data: 0x");
            put_long((long)v89);
            console_puts(" write_data: 0x");
            put_long((long)op->m_nor_word);
            console_puts("\n");
            v96 = 104LL * (int)nor->m_chip_type + table;
            v97 = *(u32 *)(v96 + 4) * (op->m_nor_prog_chip + *(u32 *)(v96 + 8));
            ss2_regs_write16(nor->m_ss2, v97, NOR_AUTOSELECT);
            ss2_regs_write16(nor->m_ss2, v97, 0);
            rc = 2;
            op->m_nor_error = 6;
            return rc & 7;
          }
        }
        ss2_regs_write16(nor->m_ss2, base, NOR_PROGRAM);
        ss2_regs_write16(nor->m_ss2, base + (unsigned int)op->m_nor_addr, op->m_nor_word);
      }
      do
        tb = (__typeof__(tb))__mftb();
      while ( (u32)tb == 0 );
      rc = 1;
      op->m_nor_started_tb = tb;
      return rc & 7;
    }
    while ( 1 )
    {
      if ( !not_timed_out )
      {
        console_puts("NOR flash is corrupted, data:");
        g_console.set_base(16);
        put_long((long)status);
        console_puts(" expect:");
        put_long((long)(*((u16 *)last_slot + 1328)));
        console_puts(" addr:");
        put_long((long)op->m_nor_addr);
        console_puts(" buf_num:");
        put_long((long)buffer_words);
        console_puts("\n");
        rc = 2;
        op->m_nor_error = 3;
        return rc & 7;
      }
      if ( !not_aborted )
        break;
      swapped = nor->m_swapped;
      if ( ((((-swapped >> 31) & 0x1FE0) + 32) & status) != 0 )
      {
        timed_out = 1;
        goto LABEL_5;
      }
      if ( (((((swapped - 1) >> 31) & 0xFFFFFE02) + 512) & status) == 0 )
        goto LABEL_5;
      aborted = 1;
      status = (u16)ss2_regs_read16(nor->m_ss2, base_less2 + last_offset + (unsigned int)op->m_nor_addr);
      not_timed_out = timed_out == 0;
      not_aborted = false;
      if ( *((u16 *)last_slot + 1328) == status )
        goto LABEL_11;
    }
    console_puts("NOR write to buffer was aborted.. data:");
    g_console.set_base(16);
    put_long((long)status);
    console_puts(" expect:");
    put_long((long)(*((u16 *)last_slot + 1328)));
    console_puts("\n");
    rc = 2;
    op->m_nor_error = 4;
  }
  else
  {
    for ( timed_out_word = false; ; timed_out_word = ((nor->m_swapped ? 0x2000 : 0x20) & data) != 0 )
    {
      data = ss2_regs_read16(nor->m_ss2, base + (unsigned int)op->m_nor_addr);
      flash_word = data;
      if ( op->m_nor_word == data )
      {
        op->m_nor_done += 2LL;
        op->m_nor_src += 2LL;
        op->m_nor_addr += 2LL;
        goto LABEL_20;
      }
      if ( timed_out_word )
        break;
    }
    console_puts("NOR is corrupted, data:");
    g_console.set_base(16);
    put_long((long)flash_word);
    console_puts(" expect:");
    put_long((long)op->m_nor_word);
    console_puts(" addr:");
    put_long((long)op->m_nor_addr);
    console_puts("\n");
    v56 = 104LL * (int)nor->m_chip_type + table;
    v57 = *(u32 *)(v56 + 4) * (op->m_nor_prog_chip + *(u32 *)(v56 + 8));
    ss2_regs_write16(nor->m_ss2, v57, NOR_AUTOSELECT);
    ss2_regs_write16(nor->m_ss2, v57, 0);
    rc = 2;
    op->m_nor_error = 3;
  }
  return rc & 7;
}

s64 nor_flash_program_stage(s64 nor, volatile starship_state *op)
{
  u64 v2;
  u64 v3;
  s64 v7;
  s64 v8;
  u64 v9;
  u64 v10;
  s64 v11;
  int v12;
  u64 v13;
  s64 v14;
  s64 v15;
  int v16;
  int v17;
  unsigned int v18;
  u64 v19;
  int status;
  s64 rc;
  u64 v22;
  s64 v23;
  u64 v24;
  u64 v25;
  unsigned int v26;
  unsigned int *v27;
  s64 v28;
  u64 v29;
  s64 v30;
  unsigned int *v31;
  u64 v32;
  int v33;
  s64 v34;
  u64 v35;
  s64 v36;
  u64 v37;
  s64 v38;
  unsigned int *v39;
  s64 v40;
  u64 v41;
  s64 v42;
  unsigned int *v43;
  u64 v44;
  int v45;
  s64 v46;
  u64 v47;
  u64 v48;
  u64 v49;
  s64 v50;

  v7 = 0;
  v8 = 0;
  v9 = 0;
  v10 = 0;
  v11 = 0;
  while ( 2 )
  {
    switch ( op->m_nor_stage )
    {
      case 0u:
        return ss2_rearm_nor_timeout(*(ss2_regs **)nor, 10000000), 0;
      case 9u:
        v12 = *(u32 *)(nor + 28);
        v13 = op->m_nor_offset;
        v14 = op->m_nor_dma_addr;
        if ( v12 == -1 )
          goto LABEL_5;
        v15 = 104LL * v12 + ((u64)g_35e880);
        v16 = *(u32 *)(v15 + 8);
        v17 = *(u8 *)(v15 + 3);
        v18 = *(u32 *)(v15 + 4);
        v19 = v18 * (v17 - v16);
        if ( v13 >= v19 )
          goto LABEL_5;
        v47 = v19 - v13;
        v48 = op->m_nor_length;
        if ( v48 > v47 )
          v48 = v47;
        op->m_nor_left = v48;
        op->m_nor_pos = v13;
        op->m_nor_dma_pos = v14;
        op->m_nor_9c8 = 0;
        v46 = op->m_nor_left;
        if ( v46 == 0 )
        {
LABEL_51:
          status = 0;
          op->m_nor_stage = v46;
LABEL_7:
          op->m_nor_stage = 0;
          op->m_nor_op = 0;
          return starship__on_complete(op->m_self, (starship *)op->m_self, (int)status);
        }
        v3 = v18;
LABEL_57:
        v49 = op->m_nor_pos;
        v9 = v49 % v3;
        op->m_nor_chip_part = v3 - v49 % v3;
        if ( op->m_nor_left >= op->m_nor_chip_part )
          v50 = op->m_nor_chip_part;
        else
          v50 = op->m_nor_left;
        op->m_nor_chip_part = v50;
        v10 = op->m_nor_chip_part;
        v11 = op->m_nor_dma_pos;
        op->m_nor_stage = 11;
        v8 = v49 / v3;
        continue;
      case 0xAu:
        v45 = *(u32 *)(nor + 28);
        v3 = 0;
        if ( v45 != -1 )
          v3 = *(unsigned int *)(104LL * v45 + ((u64)g_35e880) + 4);
        op->m_nor_left -= op->m_nor_chip_part;
        op->m_nor_dma_pos += op->m_nor_chip_part;
        op->m_nor_pos += op->m_nor_chip_part;
        v46 = op->m_nor_left;
        if ( v46 == 0 )
          goto LABEL_51;
        goto LABEL_57;
      case 0xBu:
        v33 = *(u32 *)(nor + 28);
        if ( v33 == -1 || (v3 = ((u64)g_35e880), (v34 = *(unsigned int *)(104LL * v33 + v3 + 4)) <= v9) )
        {
LABEL_5:
          op->m_nor_error = 7;
LABEL_6:
          status = 33754112;
          goto LABEL_7;
        }
        v35 = v34 - v9;
        if ( v35 > v10 )
          v35 = v10;
        op->m_nor_chip_dma_pos = v11;
        op->m_nor_chip_pos = v9;
        op->m_nor_chip_left = v35;
        op->m_nor_cur_chip = v8;
        if ( op->m_nor_chip_left != 0 )
        {
          v36 = v33;
          v37 = op->m_nor_chip_pos;
          v9 = 0;
          v38 = 104LL * v33;
          v22 = 0;
          if ( *(u8 *)(v38 + v3 + 2) != 0 )
          {
            v39 = (unsigned int *)(v38 + v3 + 40);
            v40 = *(u8 *)(v38 + v3 + 2);
            while ( 1 )
            {
              v2 = *v39;
              if ( v37 >= v2 )
              {
                v41 = v39[1];
                if ( v2 + v41 * v39[2] > v37 )
                  break;
              }
              v39 += 3;
              if ( --v40 == 0 )
              {
                v9 = 0;
                goto LABEL_43;
              }
            }
            v9 = v2 + v41 * ((v37 - v2) / v41);
LABEL_43:
            v42 = *(u8 *)(v38 + v3 + 2);
            v43 = (unsigned int *)(104 * v36 + v3 + 40);
            while ( 1 )
            {
              v44 = *v43;
              if ( v9 >= v44 )
              {
                v22 = v43[1];
                if ( v44 + v22 * v43[2] > v9 )
                  break;
              }
              v43 += 3;
              if ( --v42 == 0 )
                goto LABEL_28;
            }
          }
LABEL_29:
          v10 = op->m_nor_chip_pos - v9;
          if ( v10 + op->m_nor_chip_left > v22 )
            op->m_nor_sector_part = v22 - v10;
          else
            op->m_nor_sector_part = op->m_nor_chip_left;
          v8 = op->m_nor_cur_chip;
          v11 = op->m_nor_chip_dma_pos;
          v7 = op->m_nor_sector_part;
          op->m_nor_stage = 15;
        }
        else
        {
LABEL_52:
          v7 = 0;
          v8 = 0;
          v9 = 0;
          v10 = 0;
          v11 = 0;
          op->m_nor_stage = 10;
        }
        continue;
      case 0xCu:
        op->m_nor_chip_pos += op->m_nor_sector_part;
        op->m_nor_chip_left -= op->m_nor_sector_part;
        op->m_nor_chip_dma_pos += op->m_nor_sector_part;
        if ( op->m_nor_chip_left == 0 )
          goto LABEL_52;
        v22 = 0;
        v3 = ((u64)g_35e880);
        v9 = 0;
        v23 = *(int *)(nor + 28);
        v24 = op->m_nor_chip_pos;
        v25 = 104 * v23 + v3;
        v26 = *(u8 *)(v25 + 2);
        if ( *(u8 *)(v25 + 2) == 0 )
          goto LABEL_29;
        v27 = (unsigned int *)(104 * v23 + v3 + 40);
        v28 = v26;
        while ( 1 )
        {
          v2 = *v27;
          if ( v24 >= v2 )
          {
            v29 = v27[1];
            if ( v2 + v29 * v27[2] > v24 )
              break;
          }
          v27 += 3;
          if ( --v28 == 0 )
          {
            v9 = 0;
            goto LABEL_24;
          }
        }
        v9 = v2 + v29 * ((v24 - v2) / v29);
LABEL_24:
        v30 = v26;
        v31 = (unsigned int *)(104 * v23 + v3 + 40);
        while ( 1 )
        {
          v32 = *v31;
          if ( v9 >= v32 )
          {
            v22 = v31[1];
            if ( v32 + v22 * v31[2] > v9 )
              goto LABEL_29;
          }
          v31 += 3;
          if ( --v30 == 0 )
          {
LABEL_28:
            v22 = 0;
            goto LABEL_29;
          }
        }
      case 0xFu:
        rc = nor_flash_program_from_dma((nor_dev *)nor, (starship_state *)op, v8, v9, v10, v11, v7);
        if ( (u32)rc == 4 )
          goto LABEL_61;
        op->m_nor_stage = 16;
LABEL_10:
        if ( (u32)rc != 1 )
        {
          switch ( (u32)rc )
          {
            case 6:
              return rc;
            case 2:
              goto LABEL_6;
            case 5:
              status = 0;
              goto LABEL_7;
            default:
              break;
          }
          continue;
        }
        return ss2_rearm_nor_timeout(*(ss2_regs **)nor, 10000000), 0;
      case 0x10u:
        rc = nor_flash_verify_dma_program((nor_dev *)nor, (starship_state *)op, v3, v2);
        if ( (u32)rc != 4 )
          goto LABEL_10;
LABEL_61:
        op->m_nor_stage = 12;
        continue;
      default:
        goto LABEL_6;
    }
  }
}

s64 nor_flash_program(nor_dev *nor, s64 offset, s64 size, s64 dma_addr, s64 dma_ctx)
{
  volatile starship_state *op = (starship_state *)nor->m_op;

  op->m_nor_op = NOR_OP_PROGRAM;
  op->m_nor_stage = NOR_STAGE_START;
  op->m_nor_offset = offset;
  op->m_nor_length = size;
  op->m_nor_dma_addr = dma_addr;
  op->m_nor_dma_ctx = dma_ctx;
  op->m_nor_busy = 1;
  op->m_nor_error = 0;
  nor_flash_program_stage((s64)nor, (starship_state *)op);
  return 0;
}

s64 nor_flash_erase_stage(s64 nor, volatile starship_state *op)
{
  s64 v2;
  s64 v3;
  int v7;
  int v8;
  s64 rc;
  s64 v10;
  s64 v11;
  s64 v12;
  s64 v13;
  s64 v14;
  s64 v15;
  u64 v16;
  s64 v17;
  u64 v18;
  u64 v19;
  s64 status;
  unsigned int *v21;
  s64 v22;
  u64 v23;
  u64 v24;
  s64 v25;
  unsigned int *v26;
  u64 v27;
  s64 v28;
  s64 v29;
  s64 v30;
  int v31;
  u64 v32;
  s64 v33;
  s64 v34;
  s64 v35;
  s64 v36;
  s64 v37;
  s64 v38;
  s64 v39;
  u64 v40;
  s64 v41;
  s64 v42;
  int v43;
  u64 v44;
  s64 v45;
  s64 v46;
  int v47;
  int v48;
  unsigned int v49;
  u64 v50;
  u64 v51;
  u64 v52;
  u64 v53;
  u64 v54;
  u64 v55;
  s64 v56;
  s64 v57;
  s64 v58;
  u64 v59;
  s64 v60;
  unsigned int *v61;
  s64 v62;
  u64 v63;
  u64 v64;
  s64 v65;
  unsigned int *v66;
  u64 v67;
  u64 v68;
  u64 v69;
  s64 v70;
  s64 v71;
  s64 v72;

  while ( 2 )
  {
    switch ( op->m_nor_stage )
    {
      case 0u:
        return ss2_rearm_nor_timeout(*(ss2_regs **)nor, 10000000), 0;
      case 9u:
        v43 = *(u32 *)(nor + 28);
        v68 = 0;
        v71 = 0;
        v70 = 0;
        v69 = 0;
        v44 = op->m_nor_offset;
        v45 = op->m_nor_dma_addr;
        if ( v43 == -1 )
          goto LABEL_3;
        v46 = 104LL * v43 + ((u64)g_35e880);
        v47 = *(u32 *)(v46 + 8);
        v48 = *(u8 *)(v46 + 3);
        v49 = *(u32 *)(v46 + 4);
        v50 = v49 * (v48 - v47);
        if ( v44 >= v50 )
          goto LABEL_3;
        v51 = v50 - v44;
        v52 = op->m_nor_length;
        if ( v52 > v51 )
          v52 = v51;
        op->m_nor_left = v52;
        op->m_nor_pos = v44;
        op->m_nor_dma_pos = v45;
        op->m_nor_9c8 = 0;
        v39 = op->m_nor_left;
        if ( v39 == 0 )
        {
LABEL_62:
          v8 = 0;
          op->m_nor_stage = v39;
          goto LABEL_5;
        }
        v53 = op->m_nor_pos;
        v54 = v49;
        v55 = v53 % v49;
        op->m_nor_chip_part = v49 - v55;
        if ( op->m_nor_left >= op->m_nor_chip_part )
          v56 = op->m_nor_chip_part;
        else
          v56 = op->m_nor_left;
        op->m_nor_chip_part = v56;
        v57 = op->m_nor_dma_pos;
        v70 = op->m_nor_chip_part;
        v71 = v57;
        v69 = v55;
        op->m_nor_stage = 11;
        v68 = v53 / v54;
        continue;
      case 0xAu:
        v31 = *(u32 *)(nor + 28);
        v32 = 0;
        if ( v31 != -1 )
          v32 = *(unsigned int *)(104LL * v31 + ((u64)g_35e880) + 4);
        v33 = op->m_nor_left;
        v34 = op->m_nor_chip_part;
        v68 = 0;
        op->m_nor_left = v33 - v34;
        v35 = op->m_nor_dma_pos;
        v36 = op->m_nor_chip_part;
        v71 = 0;
        v70 = 0;
        op->m_nor_dma_pos = v35 + v36;
        v37 = op->m_nor_pos;
        v38 = op->m_nor_chip_part;
        v69 = 0;
        op->m_nor_pos = v37 + v38;
        v39 = op->m_nor_left;
        if ( v39 == 0 )
          goto LABEL_62;
        v40 = op->m_nor_pos;
        op->m_nor_chip_part = v32 - v40 % v32;
        if ( op->m_nor_left >= op->m_nor_chip_part )
          v41 = op->m_nor_chip_part;
        else
          v41 = op->m_nor_left;
        op->m_nor_chip_part = v41;
        v42 = op->m_nor_dma_pos;
        v70 = op->m_nor_chip_part;
        v71 = v42;
        v69 = v40 % v32;
        op->m_nor_stage = 11;
        v68 = v40 / v32;
        continue;
      case 0xBu:
        v7 = *(u32 *)(nor + 28);
        v2 = 0;
        if ( v7 != -1 )
        {
          v58 = ((u64)g_35e880);
          if ( *(u32 *)(104LL * v7 + v58 + 4) != 0 )
          {
            op->m_nor_chip_dma_pos = 0;
            op->m_nor_chip_pos = 0;
            op->m_nor_chip_left = 0;
            op->m_nor_cur_chip = 0;
            if ( op->m_nor_chip_left != 0 )
            {
              v3 = v7;
              v59 = op->m_nor_chip_pos;
              v16 = 0;
              v18 = 0;
              v60 = 104LL * v7;
              v2 = *(u8 *)(v60 + v58 + 2);
              if ( *(u8 *)(v60 + v58 + 2) != 0 )
              {
                v61 = (unsigned int *)(v60 + v58 + 40);
                v62 = *(u8 *)(v60 + v58 + 2);
                while ( 1 )
                {
                  v63 = *v61;
                  if ( v59 >= v63 )
                  {
                    v64 = v61[1];
                    if ( v63 + v64 * v61[2] > v59 )
                      break;
                  }
                  v61 += 3;
                  if ( --v62 == 0 )
                  {
                    v18 = 0;
                    goto LABEL_57;
                  }
                }
                v18 = v63 + v64 * ((v59 - v63) / v64);
LABEL_57:
                v2 = *(u8 *)(v60 + v58 + 2);
                v65 = v2;
                v66 = (unsigned int *)(104 * v3 + v58 + 40);
                while ( 1 )
                {
                  v67 = *v66;
                  if ( v18 >= v67 )
                  {
                    v16 = v66[1];
                    if ( v67 + v16 * v66[2] > v18 )
                      break;
                  }
                  v66 += 3;
                  if ( --v65 == 0 )
                    goto LABEL_31;
                }
              }
LABEL_32:
              v28 = op->m_nor_chip_pos - v18;
              if ( v28 + op->m_nor_chip_left > v16 )
                op->m_nor_sector_part = v16 - v28;
              else
                op->m_nor_sector_part = op->m_nor_chip_left;
              v29 = op->m_nor_chip_dma_pos;
              v30 = op->m_nor_sector_part;
              v68 = op->m_nor_cur_chip;
              v69 = v18;
              v70 = v28;
              v71 = v29;
              v72 = v30;
              op->m_nor_stage = 13;
            }
            else
            {
LABEL_63:
              op->m_nor_stage = 10;
            }
            continue;
          }
        }
LABEL_3:
        op->m_nor_error = 7;
LABEL_4:
        v8 = 33754112;
LABEL_5:
        op->m_nor_stage = 0;
        op->m_nor_op = 0;
        return starship__on_complete(op->m_self, (starship *)op->m_self, (int)v8);
      case 0xCu:
        v10 = op->m_nor_chip_pos;
        v11 = op->m_nor_sector_part;
        v68 = 0;
        op->m_nor_chip_pos = v10 + v11;
        v12 = op->m_nor_chip_left;
        v13 = op->m_nor_sector_part;
        v72 = 0;
        v71 = 0;
        op->m_nor_chip_left = v12 - v13;
        v14 = op->m_nor_chip_dma_pos;
        v15 = op->m_nor_sector_part;
        v70 = 0;
        v69 = 0;
        op->m_nor_chip_dma_pos = v14 + v15;
        if ( op->m_nor_chip_left == 0 )
          goto LABEL_63;
        v16 = 0;
        v17 = ((u64)g_35e880);
        v18 = 0;
        v3 = *(int *)(nor + 28);
        v19 = op->m_nor_chip_pos;
        status = 104 * v3 + v17;
        v2 = *(u8 *)(status + 2);
        if ( *(u8 *)(status + 2) == 0 )
          goto LABEL_32;
        v21 = (unsigned int *)(104 * v3 + v17 + 40);
        v22 = (unsigned int)v2;
        while ( 1 )
        {
          v23 = *v21;
          if ( v19 >= v23 )
          {
            v24 = v21[1];
            if ( v23 + v24 * v21[2] > v19 )
              break;
          }
          v21 += 3;
          if ( --v22 == 0 )
          {
            v18 = 0;
            goto LABEL_27;
          }
        }
        v18 = v23 + v24 * ((v19 - v23) / v24);
LABEL_27:
        v2 = (unsigned int)v2;
        v25 = (unsigned int)v2;
        v26 = (unsigned int *)(104 * v3 + v17 + 40);
        while ( 1 )
        {
          v27 = *v26;
          if ( v18 >= v27 )
          {
            v16 = v26[1];
            if ( v27 + v16 * v26[2] > v18 )
              goto LABEL_32;
          }
          v26 += 3;
          if ( --v25 == 0 )
          {
LABEL_31:
            v16 = 0;
            goto LABEL_32;
          }
        }
      case 0xDu:
        rc = nor_flash_erase_sector((nor_dev *)nor, (starship_state *)op, v68, (u64)v69, v70, v71, v72);
        op->m_nor_stage = 14;
        goto LABEL_15;
      case 0xEu:
        rc = nor_flash_verify_erased((nor_dev *)nor, (starship_state *)op, (u64 *)(&v68));
        if ( (u32)rc != 4 )
          goto LABEL_15;
        op->m_nor_stage = 15;
        continue;
      case 0xFu:
        rc = nor_flash_program_from_save((nor_dev *)nor, (starship_state *)op, v68, v69, v70, v71);
        if ( (u32)rc == 4 )
          goto LABEL_9;
        op->m_nor_stage = 16;
        goto LABEL_15;
      case 0x10u:
        rc = nor_flash_verify_saved_program((nor_dev *)nor, (starship_state *)op, v3, v2);
        if ( (u32)rc == 4 )
        {
LABEL_9:
          op->m_nor_stage = 12;
        }
        else
        {
LABEL_15:
          switch ( (u32)rc )
          {
            case 1:
              return ss2_rearm_nor_timeout(*(ss2_regs **)nor, 10000000), 0;
            case 6:
              return rc;
            case 2:
              goto LABEL_4;
            case 5:
              v8 = 0;
              goto LABEL_5;
            default:
              break;
          }
        }
        continue;
      default:
        goto LABEL_4;
    }
  }
}

s64 nor_flash_erase(nor_dev *nor, s64 offset, s64 size, s64 dma_addr, s64 dma_ctx)
{
  volatile starship_state *op = (starship_state *)nor->m_op;

  op->m_nor_op = NOR_OP_ERASE;
  op->m_nor_stage = NOR_STAGE_START;
  op->m_nor_offset = offset;
  op->m_nor_length = size;
  op->m_nor_dma_addr = dma_addr;
  op->m_nor_dma_ctx = dma_ctx;
  op->m_nor_busy = 1;
  op->m_nor_error = 0;
  nor_flash_erase_stage((s64)nor, (starship_state *)op);
  return 0;
}

s64 nor_flash_write_stage(s64 nor, volatile starship_state *op)
{
  s64 v2;
  s64 v3;
  int v7;
  int v8;
  s64 rc;
  s64 v10;
  s64 v11;
  s64 v12;
  s64 v13;
  s64 v14;
  s64 v15;
  u64 v16;
  s64 v17;
  u64 v18;
  u64 v19;
  s64 status;
  unsigned int *v21;
  s64 v22;
  u64 v23;
  u64 v24;
  s64 v25;
  unsigned int *v26;
  u64 v27;
  s64 v28;
  s64 v29;
  u64 v30;
  int v31;
  u64 v32;
  s64 v33;
  s64 v34;
  s64 v35;
  s64 v36;
  s64 v37;
  s64 v38;
  s64 v39;
  u64 v40;
  s64 v41;
  s64 v42;
  int v43;
  u64 v44;
  s64 v45;
  s64 v46;
  int v47;
  int v48;
  unsigned int v49;
  u64 v50;
  u64 v51;
  u64 v52;
  u64 v53;
  u64 v54;
  u64 v55;
  s64 v56;
  s64 v57;
  u64 v58;
  s64 v59;
  unsigned int *v60;
  s64 v61;
  u64 v62;
  u64 v63;
  s64 v64;
  unsigned int *v65;
  u64 v66;
  u64 v67;
  u64 v68;
  s64 v69;
  s64 v70;
  u64 v71;

  while ( 2 )
  {
    switch ( op->m_nor_stage )
    {
      case 0u:
        return ss2_rearm_nor_timeout(*(ss2_regs **)nor, 10000000), 0;
      case 9u:
        v43 = *(u32 *)(nor + 28);
        v67 = 0;
        v70 = 0;
        v69 = 0;
        v68 = 0;
        v44 = op->m_nor_offset;
        v45 = op->m_nor_dma_addr;
        if ( v43 == -1 )
          goto LABEL_3;
        v46 = 104LL * v43 + ((u64)g_35e880);
        v47 = *(u32 *)(v46 + 8);
        v48 = *(u8 *)(v46 + 3);
        v49 = *(u32 *)(v46 + 4);
        v50 = v49 * (v48 - v47);
        if ( v44 >= v50 )
          goto LABEL_3;
        v51 = v50 - v44;
        v52 = op->m_nor_length;
        if ( v52 > v51 )
          v52 = v51;
        op->m_nor_left = v52;
        op->m_nor_pos = v44;
        op->m_nor_dma_pos = v45;
        op->m_nor_9c8 = 0;
        v39 = op->m_nor_left;
        if ( v39 == 0 )
        {
LABEL_61:
          v8 = 0;
          op->m_nor_stage = v39;
          goto LABEL_5;
        }
        v53 = op->m_nor_pos;
        v54 = v49;
        v55 = v53 % v49;
        op->m_nor_chip_part = v49 - v55;
        if ( op->m_nor_left < op->m_nor_chip_part )
          op->m_nor_chip_part = op->m_nor_left;
        v56 = op->m_nor_dma_pos;
        v69 = op->m_nor_chip_part;
        v70 = v56;
        v68 = v55;
        op->m_nor_stage = 11;
        v67 = v53 / v54;
        continue;
      case 0xAu:
        v31 = *(u32 *)(nor + 28);
        v32 = 0;
        if ( v31 != -1 )
          v32 = *(unsigned int *)(104LL * v31 + ((u64)g_35e880) + 4);
        v33 = op->m_nor_left;
        v34 = op->m_nor_chip_part;
        v67 = 0;
        op->m_nor_left = v33 - v34;
        v35 = op->m_nor_dma_pos;
        v36 = op->m_nor_chip_part;
        v70 = 0;
        v69 = 0;
        op->m_nor_dma_pos = v35 + v36;
        v37 = op->m_nor_pos;
        v38 = op->m_nor_chip_part;
        v68 = 0;
        op->m_nor_pos = v37 + v38;
        v39 = op->m_nor_left;
        if ( v39 == 0 )
          goto LABEL_61;
        v40 = op->m_nor_pos;
        op->m_nor_chip_part = v32 - v40 % v32;
        if ( op->m_nor_left >= op->m_nor_chip_part )
          v41 = op->m_nor_chip_part;
        else
          v41 = op->m_nor_left;
        op->m_nor_chip_part = v41;
        v42 = op->m_nor_dma_pos;
        v69 = op->m_nor_chip_part;
        v70 = v42;
        v68 = v40 % v32;
        op->m_nor_stage = 11;
        v67 = v40 / v32;
        continue;
      case 0xBu:
        v7 = *(u32 *)(nor + 28);
        v2 = 0;
        if ( v7 != -1 )
        {
          v57 = ((u64)g_35e880);
          if ( *(u32 *)(104LL * v7 + v57 + 4) != 0 )
          {
            op->m_nor_chip_dma_pos = 0;
            op->m_nor_chip_pos = 0;
            op->m_nor_chip_left = 0;
            op->m_nor_cur_chip = 0;
            if ( op->m_nor_chip_left != 0 )
            {
              v3 = v7;
              v58 = op->m_nor_chip_pos;
              v16 = 0;
              v18 = 0;
              v59 = 104LL * v7;
              v2 = *(u8 *)(v59 + v57 + 2);
              if ( *(u8 *)(v59 + v57 + 2) != 0 )
              {
                v60 = (unsigned int *)(v59 + v57 + 40);
                v61 = *(u8 *)(v59 + v57 + 2);
                while ( 1 )
                {
                  v62 = *v60;
                  if ( v58 >= v62 )
                  {
                    v63 = v60[1];
                    if ( v62 + v63 * v60[2] > v58 )
                      break;
                  }
                  v60 += 3;
                  if ( --v61 == 0 )
                  {
                    v18 = 0;
                    goto LABEL_56;
                  }
                }
                v18 = v62 + v63 * ((v58 - v62) / v63);
LABEL_56:
                v2 = *(u8 *)(v59 + v57 + 2);
                v64 = v2;
                v65 = (unsigned int *)(104 * v3 + v57 + 40);
                while ( 1 )
                {
                  v66 = *v65;
                  if ( v18 >= v66 )
                  {
                    v16 = v65[1];
                    if ( v66 + v16 * v65[2] > v18 )
                      break;
                  }
                  v65 += 3;
                  if ( --v64 == 0 )
                    goto LABEL_31;
                }
              }
LABEL_32:
              v28 = op->m_nor_chip_pos - v18;
              if ( v28 + op->m_nor_chip_left > v16 )
                op->m_nor_sector_part = v16 - v28;
              else
                op->m_nor_sector_part = op->m_nor_chip_left;
              v29 = op->m_nor_chip_dma_pos;
              v30 = op->m_nor_sector_part;
              v67 = op->m_nor_cur_chip;
              v68 = v18;
              v69 = v28;
              v70 = v29;
              v71 = v30;
              op->m_nor_stage = 13;
            }
            else
            {
LABEL_62:
              op->m_nor_stage = 10;
            }
            continue;
          }
        }
LABEL_3:
        op->m_nor_error = 7;
LABEL_4:
        v8 = 33754112;
LABEL_5:
        op->m_nor_stage = 0;
        op->m_nor_op = 0;
        return starship__on_complete(op->m_self, (starship *)op->m_self, (int)v8);
      case 0xCu:
        v10 = op->m_nor_chip_pos;
        v11 = op->m_nor_sector_part;
        v67 = 0;
        op->m_nor_chip_pos = v10 + v11;
        v12 = op->m_nor_chip_left;
        v13 = op->m_nor_sector_part;
        v71 = 0;
        v70 = 0;
        op->m_nor_chip_left = v12 - v13;
        v14 = op->m_nor_chip_dma_pos;
        v15 = op->m_nor_sector_part;
        v69 = 0;
        v68 = 0;
        op->m_nor_chip_dma_pos = v14 + v15;
        if ( op->m_nor_chip_left == 0 )
          goto LABEL_62;
        v16 = 0;
        v17 = ((u64)g_35e880);
        v18 = 0;
        v3 = *(int *)(nor + 28);
        v19 = op->m_nor_chip_pos;
        status = 104 * v3 + v17;
        v2 = *(u8 *)(status + 2);
        if ( *(u8 *)(status + 2) == 0 )
          goto LABEL_32;
        v21 = (unsigned int *)(104 * v3 + v17 + 40);
        v22 = (unsigned int)v2;
        while ( 1 )
        {
          v23 = *v21;
          if ( v19 >= v23 )
          {
            v24 = v21[1];
            if ( v23 + v24 * v21[2] > v19 )
              break;
          }
          v21 += 3;
          if ( --v22 == 0 )
          {
            v18 = 0;
            goto LABEL_27;
          }
        }
        v18 = v23 + v24 * ((v19 - v23) / v24);
LABEL_27:
        v2 = (unsigned int)v2;
        v25 = (unsigned int)v2;
        v26 = (unsigned int *)(104 * v3 + v17 + 40);
        while ( 1 )
        {
          v27 = *v26;
          if ( v18 >= v27 )
          {
            v16 = v26[1];
            if ( v27 + v16 * v26[2] > v18 )
              goto LABEL_32;
          }
          v26 += 3;
          if ( --v25 == 0 )
          {
LABEL_31:
            v16 = 0;
            goto LABEL_32;
          }
        }
      case 0xDu:
        rc = nor_flash_erase_sector_for_write((nor_dev *)nor, (starship_state *)op, v67, (u64)v68, v69, v70, (u64)v71);
        op->m_nor_stage = 14;
        goto LABEL_15;
      case 0xEu:
        rc = nor_flash_verify_erased((nor_dev *)nor, (starship_state *)op, (u64 *)(&v67));
        if ( (u32)rc != 4 )
          goto LABEL_15;
        op->m_nor_stage = 15;
        continue;
      case 0xFu:
        rc = nor_flash_program_from_save((nor_dev *)nor, (starship_state *)op, v67, v68, v69, v70);
        if ( (u32)rc == 4 )
          goto LABEL_9;
        op->m_nor_stage = 16;
        goto LABEL_15;
      case 0x10u:
        rc = nor_flash_verify_saved_program((nor_dev *)nor, (starship_state *)op, v3, v2);
        if ( (u32)rc == 4 )
        {
LABEL_9:
          op->m_nor_stage = 12;
        }
        else
        {
LABEL_15:
          switch ( (u32)rc )
          {
            case 1:
              return ss2_rearm_nor_timeout(*(ss2_regs **)nor, 10000000), 0;
            case 6:
              return rc;
            case 2:
              goto LABEL_4;
            case 5:
              v8 = 0;
              goto LABEL_5;
            default:
              break;
          }
        }
        continue;
      default:
        goto LABEL_4;
    }
  }
}

s64 nor_flash_continue(s64 a1, starship_state *op)
{
  unsigned int op_code;

  ((volatile starship_state *)op)->m_nor_waiting = 0;
  op_code = ((volatile starship_state *)op)->m_nor_op;
  switch ( op_code )
  {
    case NOR_OP_ERASE:
      return nor_flash_erase_stage(op->m_sp_tp, (starship_state *)op);
    case NOR_OP_PROGRAM:
      return nor_flash_program_stage(op->m_sp_tp, (starship_state *)op);
    case NOR_OP_WRITE:
      return nor_flash_write_stage(op->m_sp_tp, (starship_state *)op);
    default:
      break;
  }
  return a1;
}

s64 nor_flash_write(nor_dev *nor, s64 offset, s64 size, s64 dma_addr, s64 dma_ctx)
{
  volatile starship_state *op = (starship_state *)nor->m_op;

  op->m_nor_op = NOR_OP_WRITE;
  op->m_nor_stage = NOR_STAGE_START;
  op->m_nor_offset = offset;
  op->m_nor_length = size;
  op->m_nor_dma_addr = dma_addr;
  op->m_nor_dma_ctx = dma_ctx;
  op->m_nor_busy = 1;
  op->m_nor_error = 0;
  nor_flash_write_stage((s64)nor, (starship_state *)op);
  return 0;
}
