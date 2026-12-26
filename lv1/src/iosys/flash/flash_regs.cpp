#include "iosys_sb_flash.h"
#include "iosys_device.h"
#include "iosys_ioif.h"
#include "iosys_sb_epcic.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

enum {
    SS2_DATA = 0x44000,
    SS2_REG04 = 0x44004,
    SS2_COUNT = 0x44006,
    SS2_ADR_HIGH = 0x44008,
    SS2_ADR_LOW = 0x4400A,
    SS2_CMD = 0x4400C,
    SS2_REG0E = 0x4400E,
    SS2_REG10 = 0x44010,
    SS2_INTENREG = 0x44012,
    SS2_REG14 = 0x44014,
    SS2_REG16 = 0x44016,
    SS2_REG18 = 0x44018,
    SS2_EXT20 = 0x44020,
    SS2_EXT22 = 0x44022,
    SS2_EXT38 = 0x44038,
    SS2_EXT3A = 0x4403A,
    SS2_REG40 = 0x44040,
    SS2_REG42 = 0x44042
};

extern char g_35eb68[];

u16 ss2_regs_read_44018(s64 regs);
u16 ss2_regs_read_adr_low(s64 regs);
u16 ss2_regs_read_adr_high(s64 regs);
u16 ss2_regs_read_count(s64 regs);
u16 ss2_regs_read_data16(s64 regs);
void ss2_regs_write_4403a(s64 regs, u16 v);
void ss2_regs_write_44038(s64 regs, u16 v);
void ss2_regs_write_44022(s64 regs, u16 v);
void ss2_regs_write_44020(s64 regs, u16 v);
void ss2_regs_write_44018(s64 regs, u16 v);
void ss2_regs_write_command(s64 regs, u16 v);
void ss2_regs_write_adr_low(s64 regs, u16 v);
void ss2_regs_write_adr_high(s64 regs, u16 v);
void ss2_regs_write_count(s64 regs, u16 v);
void ss2_regs_write_44004(s64 regs, u16 v);
void ss2_regs_write_data16(s64 regs, u16 v);

void ss2_regs_write_data(s64 *proto, u8 *buf, unsigned int size)
{
  if ( buf != 0 )
  {
    u8 *p = buf;

    for ( unsigned int i = 0; i != size / 2; i++ )
    {
      ss2_regs_write_data16(*proto, (p[0] << 8) | p[1]);
      p += 2;
    }
  }
  __eieio();
}

void ss2_regs_read_data(s64 *proto, u64 buf, unsigned int size)
{
  if ( buf != 0 )
  {
    u8 *p = (u8 *)buf;

    for ( unsigned int i = 0; i != size / 2; i++ )
    {
      u16 v = ss2_regs_read_data16(*proto);
      p[1] = v;
      p[0] = v >> 8;
      p += 2;
    }
  }
  else
  {
    for ( unsigned int i = 0; i != size / 2; i++ )
      ss2_regs_read_data16(*proto);
  }
  __eieio();
}

void ss2_regs_issue_command(s64 *proto, u16 command)
{
  ss2_regs_write_command(*proto, command);
  __eieio();
}

void ss2_regs_write_taskfile(s64 *proto, u16 *tf)
{
  if ( tf[14] == 1 )
  {
    ss2_regs_write_44020(*proto, tf[15]);
    ss2_regs_write_44022(*proto, tf[16]);
    ss2_regs_write_44038(*proto, tf[17]);
    ss2_regs_write_4403a(*proto, tf[18]);
  }
  ss2_regs_write_44004(*proto, *tf);
  ss2_regs_write_count(*proto, tf[1]);
  ss2_regs_write_adr_high(*proto, tf[3]);
  ss2_regs_write_adr_low(*proto, tf[2]);
  ss2_regs_write_44012(*proto, tf[4]);
  ss2_regs_write_44018(*proto, tf[6]);
  __eieio();
}

void ss2_regs_read_taskfile(s64 *proto, u16 *tf)
{
  tf[0] = ss2_regs_read_count(*proto);
  tf[1] = ss2_regs_read_adr_low(*proto);
  tf[2] = ss2_regs_read_adr_high(*proto);
  tf[3] = ss2_regs_read_44018(*proto);
  __eieio();
}

ss2_regs::ss2_regs(s64 io, int device_index, int block_index, s64 owner)
{
  m_ioif = io;
  m_device_index = device_index;
  m_index = block_index;
  m_state = owner;
  m_reserved = 0;
  m_irq_ss = 0;
  m_irq_dma = 0;
  m_irq_nor = 0;
}

s64 ss2_regs_set_dma_size(s64 regs, s64 unused, unsigned int value)
{
  ((ss2_regs *)regs)->m_dma_sb_addr = value;
  return regs;
}

u32 ss2_regs_chip_id(s64 regs)
{
  return ((ioif *)((ss2_regs *)regs)->m_ioif)->chip_id_word();
}

s64 ss2_regs_io_base(s64 regs)
{
  if ( ((ss2_regs *)regs)->m_use_core != 0 )
    return (unsigned int)((sb_core *)((ss2_regs *)regs)->m_core)->block_address(0, (int)0);
  else
    return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->io_address();
}

s64 ss2_regs_buffer_io_base(s64 regs)
{
  if ( ((ss2_regs *)regs)->m_use_core != 0 )
    return (unsigned int)((sb_core *)((ss2_regs *)regs)->m_core)->block_address(0, (int)0x40000);
  else
    return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->io_address() + 0x40000;
}

u16 ss2_regs_read_44042(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_REG42);
}

u16 ss2_regs_read_44040(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_REG40);
}

u16 ss2_regs_read16(s64 regs, s64 off)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(off);
}

u16 ss2_regs_read_44018(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_REG18);
}

u16 ss2_regs_read_44016(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_REG16);
}

u16 ss2_regs_read_44014(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_REG14);
}

u16 ss2_regs_read_44010(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_REG10);
}

u16 ss2_regs_read_4400e(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_REG0E);
}

u16 ss2_regs_read_adr_low(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_ADR_LOW);
}

u16 ss2_regs_read_adr_high(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_ADR_HIGH);
}

u16 ss2_regs_read_count(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_COUNT);
}

u16 ss2_regs_read_data16(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->read16(SS2_DATA);
}

void ss2_regs_write_4403a(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_EXT3A, v);
}

void ss2_regs_write_44038(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_EXT38, v);
}

void ss2_regs_write_44022(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_EXT22, v);
}

void ss2_regs_write_44020(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_EXT20, v);
}

void ss2_regs_write16(s64 regs, s64 off, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(off, v);
  __eieio();
}

void ss2_regs_write_44018(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_REG18, v);
}

void ss2_regs_write_44014(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_REG14, v);
  __eieio();
}

void ss2_regs_write_44012(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_INTENREG, v);
  __eieio();
}

void ss2_regs_write_44010(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_REG10, v);
  __eieio();
}

void ss2_regs_write_command(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_CMD, v);
}

void ss2_regs_write_adr_low(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_ADR_LOW, v);
}

void ss2_regs_write_adr_high(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_ADR_HIGH, v);
}

void ss2_regs_write_count(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_COUNT, v);
}

void ss2_regs_write_44004(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_REG04, v);
}

void ss2_regs_write_data16(s64 regs, u16 v)
{
  ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->write16(SS2_DATA, v);
}

u64 ss2_regs_address(s64 regs)
{
  return ((sb_reg_block *)((ss2_regs *)regs)->m_reg_block)->address();
}

void ss2_regs_puts(s64 regs, const char *s)
{
  serial_write(s, strlen(s));
}

ss2_regs::~ss2_regs()
{
  if ( m_reserved != 0 )
    ((ioif_device *)m_device)->release(m_reserved);
  if ( m_irq_ss != 0 )
  {
    if ( ((starship_state *)m_state)->m_flash_type == 3 )
      ((ioif_device *)m_device)->free_irq((ioif_irq *)m_irq_ss, 46);
    else
      ((ioif_device *)m_device)->free_irq((ioif_irq *)m_irq_ss, 48);
  }
  if ( m_irq_nor != 0 )
    ((ioif_device *)m_device)->free_irq((ioif_irq *)m_irq_nor, 50);
  if ( m_irq_dma != 0 )
    ((ioif_device *)m_device)->free_irq((ioif_irq *)m_irq_dma, 40);
}
