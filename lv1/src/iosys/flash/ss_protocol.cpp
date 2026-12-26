#include "iosys_sb_flash.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

extern char g_3699b0[];

struct ss_proto {
    s64 m_regs;
    ss_taskfile m_tf;
};

#define ss_log_level (*(volatile int *)g_3699b0)

static inline s64 ss_tb()
{
  s64 tb;

  do
    __asm__ volatile("mftb %0" : "=r"(tb));
  while ( __builtin_expect((u32)tb == 0, 0) );
  return tb;
}

static inline void ss_delay(s64 ticks)
{
  s64 end = ss_tb() + ticks;

  __asm__ volatile("mr 1,1");
  while ( end > ss_tb() )
    ;
  __asm__ volatile("mr 2,2");
}

s64 ss_cmd_issue_ext(ss_cmd *cmd, s64 buf, s64 taskfile)
{
  cmd->m_tf.m_buffer = buf;
  cmd->m_tf.m_reg04 = *(u16 *)taskfile;
  cmd->m_tf.m_reg18 = *(u16 *)(taskfile + 10);
  cmd->m_tf.m_count = *(u16 *)(taskfile + 2);
  cmd->m_tf.m_adr_low = *(u16 *)(taskfile + 4);
  cmd->m_tf.m_adr_high = *(u16 *)(taskfile + 6);
  cmd->m_tf.m_ext_reg20 = *(u16 *)(taskfile + 20);
  cmd->m_tf.m_ext_reg22 = *(u16 *)(taskfile + 22);
  cmd->m_tf.m_ext_reg38 = *(u16 *)(taskfile + 24);
  cmd->m_tf.m_ext_reg3a = *(u16 *)(taskfile + 26);
  cmd->m_tf.m_ext_2e = *(u16 *)(taskfile + 28);
  cmd->m_tf.m_command = *(u16 *)(taskfile + 8);
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_protocol = *(u16 *)(taskfile + 12);
  cmd->m_tf.m_dir_in = *(u16 *)(taskfile + 14);
  cmd->m_tf.m_ext = 1;
  cmd->m_tf.m_size = *(u32 *)(taskfile + 16);
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_issue(ss_cmd *cmd, s64 buf, s64 taskfile)
{
  u16 v6;

  cmd->m_tf.m_buffer = buf;
  cmd->m_tf.m_reg04 = *(u16 *)taskfile;
  cmd->m_tf.m_reg18 = *(u16 *)(taskfile + 10);
  cmd->m_tf.m_count = *(u16 *)(taskfile + 2);
  cmd->m_tf.m_adr_low = *(u16 *)(taskfile + 4);
  cmd->m_tf.m_adr_high = *(u16 *)(taskfile + 6);
  v6 = *(u16 *)(taskfile + 8);
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_command = v6;
  cmd->m_tf.m_protocol = *(u16 *)(taskfile + 12);
  cmd->m_tf.m_dir_in = *(u16 *)(taskfile + 14);
  cmd->m_tf.m_ext = 0;
  cmd->m_tf.m_size = *(u32 *)(taskfile + 16);
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_51(ss_cmd *cmd)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_command = 0x51;
  cmd->m_tf.m_count = 0;
  cmd->m_tf.m_int_enable = 12;
  cmd->m_tf.m_adr_low = 0;
  cmd->m_tf.m_adr_high = 0;
  cmd->m_tf.m_protocol = 0;
  cmd->m_tf.m_buffer = 0;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_size = 0;
  cmd->m_tf.m_ext = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_erase(ss_cmd *cmd, u64 lsn, s16 nsec)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_adr_low = lsn;
  cmd->m_tf.m_adr_high = lsn >> 16;
  cmd->m_tf.m_command = 0x40;
  cmd->m_tf.m_int_enable = 12;
  cmd->m_tf.m_count = nsec;
  cmd->m_tf.m_protocol = 0;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_buffer = 0;
  cmd->m_tf.m_size = 0;
  cmd->m_tf.m_ext = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_0c(ss_cmd *cmd, s16 count)
{
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_command = 0x0C;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_adr_low = 0;
  cmd->m_tf.m_count = count;
  cmd->m_tf.m_adr_high = 0;
  cmd->m_tf.m_protocol = 0;
  cmd->m_tf.m_buffer = 0;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_size = 0;
  cmd->m_tf.m_ext = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_840c(ss_cmd *cmd)
{
  cmd->m_tf.m_ext_reg38 = 0x4000;
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_ext_reg3a = 512;
  cmd->m_tf.m_count = 0;
  cmd->m_tf.m_adr_low = 0;
  cmd->m_tf.m_adr_high = 0;
  cmd->m_tf.m_ext = 1;
  cmd->m_tf.m_ext_reg20 = 0;
  cmd->m_tf.m_ext_reg22 = 0;
  cmd->m_tf.m_protocol = 0;
  cmd->m_tf.m_ext_2e = 1;
  cmd->m_tf.m_command = 0x840C;
  cmd->m_tf.m_buffer = 0;
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_size = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_840d(ss_cmd *cmd)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_ext_reg38 = 0x4000;
  cmd->m_tf.m_ext_reg3a = 512;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_count = 0;
  cmd->m_tf.m_adr_low = 0;
  cmd->m_tf.m_adr_high = 0;
  cmd->m_tf.m_ext = 1;
  cmd->m_tf.m_ext_reg20 = 1;
  cmd->m_tf.m_ext_reg22 = 0;
  cmd->m_tf.m_protocol = 0;
  cmd->m_tf.m_ext_2e = 1;
  cmd->m_tf.m_buffer = 0;
  cmd->m_tf.m_command = 0x840D;
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_size = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_8d19(ss_cmd *cmd, s64 buf, u64 lsn, int nsec)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_count = nsec;
  cmd->m_tf.m_adr_low = 0;
  cmd->m_tf.m_adr_high = 0;
  cmd->m_tf.m_ext = 1;
  cmd->m_tf.m_ext_reg20 = lsn >> 16;
  cmd->m_tf.m_ext_reg22 = lsn;
  cmd->m_tf.m_ext_reg38 = 0x4000;
  cmd->m_tf.m_ext_reg3a = 512;
  cmd->m_tf.m_ext_2e = 1;
  cmd->m_tf.m_buffer = buf;
  cmd->m_tf.m_command = 0x8D19;
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_protocol = 3;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_size = nsec << 9;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_8417(ss_cmd *cmd, s16 a2, bool bit15)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_ext_reg20 = bit15 ? 0x8000 : 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_ext_reg38 = 0x4000;
  cmd->m_tf.m_ext_reg3a = 512;
  cmd->m_tf.m_count = 0;
  cmd->m_tf.m_adr_low = 0;
  cmd->m_tf.m_adr_high = 0;
  cmd->m_tf.m_ext = 1;
  cmd->m_tf.m_ext_2e = 1;
  cmd->m_tf.m_command = 0x8417;
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_protocol = 0;
  cmd->m_tf.m_ext_reg22 = a2;
  cmd->m_tf.m_buffer = 0;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_size = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_identify(ss_cmd *cmd, s64 buf)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_command = 0x08;
  cmd->m_tf.m_count = 0;
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_adr_low = 0;
  cmd->m_tf.m_adr_high = 1;
  cmd->m_tf.m_protocol = 1;
  cmd->m_tf.m_buffer = buf;
  cmd->m_tf.m_dir_in = 1;
  cmd->m_tf.m_size = 512;
  cmd->m_tf.m_ext = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_write_dma(ss_cmd *cmd, s64 buf, u64 lsn, int nsec)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_count = nsec;
  cmd->m_tf.m_adr_low = lsn;
  cmd->m_tf.m_adr_high = lsn >> 16;
  cmd->m_tf.m_dir_in = 0;
  cmd->m_tf.m_command = 0x38;
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_buffer = buf;
  cmd->m_tf.m_protocol = 3;
  cmd->m_tf.m_size = nsec << 9;
  cmd->m_tf.m_ext = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

s64 ss_cmd_read_dma(ss_cmd *cmd, s64 buf, u64 lsn, int nsec)
{
  cmd->m_tf.m_reg04 = 0;
  cmd->m_tf.m_reg18 = 0;
  cmd->m_tf.m_count = 0;
  cmd->m_tf.m_adr_low = lsn;
  cmd->m_tf.m_adr_high = lsn >> 16;
  cmd->m_tf.m_command = 0x18;
  cmd->m_tf.m_int_enable = 15;
  cmd->m_tf.m_buffer = buf;
  cmd->m_tf.m_protocol = 3;
  cmd->m_tf.m_dir_in = 1;
  cmd->m_tf.m_size = nsec << 9;
  cmd->m_tf.m_ext = 0;
  return ss_operation((s64 *)cmd->m_proto, &cmd->m_tf, &cmd->m_30);
}

void ss_get_result(s64 *proto, u16 *out)
{
  u16 tf[4];

  ss2_regs_read_taskfile(proto, tf);
  out[1] = tf[0];
  out[2] = tf[1];
  out[3] = tf[2];
  out[5] = tf[3];
}

int sw_reset_ptcl(s64 *proto)
{
  int i = 0;
  int err;

  ss2_regs_write_44014(*proto, 1);
  while ( (ss2_regs_read_44014(*proto) & 1) != 0 )
  {
    ss_delay(100000);
    if ( i++ == 299 )
      break;
  }
  err = (u8)(ss2_regs_read_4400e(*proto) >> 8);
  if ( ss_log_level > 0 )
  {
    console_puts("SWResetPtcl() ERROR:0x");
    put_long(err);
    console_puts("\n");
  }
  if ( err == 0 && i == 241 )
    err = -1;
  return err;
}

s64 ss2_hw_reset(s64 *proto)
{
  int i;
  int err;
  s64 rc;

  ss_delay(100000);
  for ( i = 0; ; )
  {
    if ( (ss2_regs_read_44014(*proto) & 2) == 0 && (ss2_regs_read_4400e(*proto) & 1) != 0 )
      break;
    ss_delay(100000);
    if ( i++ == 299 )
      break;
  }
  err = (u8)(ss2_regs_read_4400e(*proto) >> 8);
  if ( err != 0 )
  {
    rc = err;
    if ( ss_log_level >= 0 )
    {
      console_puts("SS2 HW Reset ERROR:0x");
      put_long(rc);
      console_puts("\n");
    }
  }
  else if ( i == 241 )
    rc = -1;
  else
    rc = 0;
  return rc;
}

int ss_transfer(s64 *proto, ss_taskfile *tf, unsigned int more)
{
  int rc;

  ss2_arm_timeout((ss2_regs *)*proto, 30000000);
  if ( ss_log_level > 0 )
  {
    console_puts("SSTransfer Start. Protcol:");
    put_long(tf->m_protocol);
    console_puts("\n");
  }
  switch ( tf->m_protocol )
  {
    case 0:
      rc = 0;
      break;
    case 1:
      if ( ss_log_level > 0 )
        console_puts("SSTransfer PIO IN\n");
      rc = 0;
      ss2_regs_read_data(proto, tf->m_buffer, 512);
      break;
    case 2:
      if ( ss_log_level > 0 )
        console_puts("SSTransfer PIO OUT\n");
      rc = 0;
      ss2_regs_write_data(proto, (u8 *)tf->m_buffer, 512);
      break;
    case 3:
      if ( ss_log_level > 0 )
        console_puts("SSTransfer DMA \n");
      rc = 0;
      kick_dma((ss2_regs *)*proto, tf->m_dir_in, 0, tf->m_size, more);
      break;
    default:
      rc = -1;
      break;
  }
  if ( ss_log_level > 0 )
    console_puts("SSTransfer End.\n");
  return rc;
}

s64 ss_operation(s64 *proto, ss_taskfile *tf, u64 *unused)
{
  ss_proto *p = (ss_proto *)proto;

  __eieio();
  __builtin_memcpy(&p->m_tf, tf, sizeof *tf);
  if ( ss_log_level > 0 )
  {
    console_puts("SSOperation cmd:");
    put_long(tf->m_command);
    console_puts(" stat:");
    put_long((u16)ss2_regs_read_4400e(p->m_regs));
    console_puts(" istat:");
    put_long((u16)ss2_regs_read_44010(p->m_regs));
    console_puts("\n");
  }
  ss2_arm_timeout((ss2_regs *)p->m_regs, 30000000);
  ss2_regs_write_44010(p->m_regs, 15);
  ss2_regs_write_taskfile(proto, (u16 *)tf);
  ss2_regs_issue_command(proto, tf->m_command);
  return 0;
}
