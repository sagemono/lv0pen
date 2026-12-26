#define STARSHIP_STATE_FULL
#define DMA_BUFF_MAP_INT
#include "iosys_sb_flash.h"
#include "encdec_device.h"
#include "iosys_ioif.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_counter.h"
#include "spin_lock.h"
#include "io_irq.h"

static iosys_unit s_iosys_unit;
static second_unit s_second_unit;

extern char g_35e6e8[];
extern char g_373e48[];

extern __thread irq_plug_target t_hv_thread;

s64 storage_mirror_device__ctor(s64, s64, s64, s64);
s64 hv_log__write(u64, u64, u64, u64, u64, u64, u64);
u64 check_access(s64, s64, s64, s64);

s64 ss_cmd_8417_count(ss_cmd *cmd, u16 count, bool bit15) __asm__("_Z11ss_cmd_8417P6ss_cmdsb");

enum rw_status { RW_OK = 0, RW_BAD_REQUEST = 0x2050000 };

s64 starship__get_type(starship *ship);
s64 starship__get_bus_device(starship *ship);
s64 starship__v44();
s64 starship__copy_command_result(starship *ship);
unsigned int starship__nor_rw(starship *ship, u64 lsn, u32 nsec, u64 ea, u32 flags, u64 tag, u64 lpar);
rw_status starship__emmc_edec_read(starship *ship, s64 lsn, unsigned int nsec, s64 ea, char flags, s64 tag, int a7);
unsigned int starship__nand_edec_read(starship *ship, s64 lsn, unsigned int nsec, s64 ea, char flags, s64 tag);
rw_status starship__emmc_rw(starship *ship, s64 lsn, unsigned int nsec, s64 ea, u32 flags, s64 tag);
unsigned int starship__nand_rw(starship *ship, u64 lsn, u32 nsec, u64 ea, u32 flags, u64 tag);
unsigned int starship__nand_edec_rw(starship *ship, s64 lsn, unsigned int nsec, s64 ea, char flags, s64 tag);
int starship__confirm_request(starship *ship, u64 tag);
int starship__abort_request(starship *ship, u64 tag);
s64 starship__on_identify(starship *ship);
int starship__on_test_read(starship *ship);
rw_status starship__emmc_edec_write(starship *ship, s64 lsn, unsigned int nsec, s64 ea, u32 flags, s64 tag, int a7);
rw_status starship__nor_edec_read(starship *ship, s64 lsn, unsigned int nsec, s64 ea, s64 flags, s64 tag);
s64 starship__issue_rw(starship *ship, s64 lsn, unsigned int nsec, s64 ea, s64 real, unsigned int flags, s64 tag, s64 lpar);
s64 starship__exec_command(starship *ship, unsigned int a2, s64 a3, unsigned int a4, s64 *a5, s64 a6, unsigned int a7, u16 *a8, s64 a9, s64 a10);
int starship__queue_command(starship *ship, s64 a2, unsigned int a3, s64 a4, unsigned int a5, s64 a6, unsigned int a7, s64 a8, int a9);
int starship__start_command(starship *ship, s64 a2, unsigned int a3, s64 a4, unsigned int a5, s64 a6, unsigned int a7, u64 *tag);
s64 starship__v43(starship *ship);
void starship__intr_emmc_ext_write(s64 result, starship *ship);
void starship__intr_emmc_rw(s64 result, starship *ship);
void starship__intr_emmc_edec_read(s64 result, starship *ship, int edec);
s64 starship__intr_emmc_edec_ext_write(s64 result, starship *ship, int a3);
s64 starship__intr_emmc_edec_write(s64 result, starship *ship, int a3);
void starship__intr_command_result(s64 result, starship *ship);
void starship__intr_command_result_timed(s64 result, starship *ship);
void starship__intr_nand_edec_write(s64 result, starship *ship);
void starship__intr_nand_edec_read(s64 result, starship *ship);
void starship__on_edec_done(starship *ship);
void starship__on_nand_edec_done(starship *ship);
void starship__intr_nand_rw(s64 a1, starship *ship);
void starship__intr_command(s64 a1, starship *ship);
int starship__start_rw(starship *ship, s64 lpar, s64 lsn, unsigned int nsec, s64 ea, int flags, s64 *tag);
s64 starship__nor_edec_step(s64 a1, starship *ship);
void starship__on_timeout(starship *ship);
s64 starship__on_nor_edec_done(starship *ship);

static inline long starship_tb()
{
  long tb;
  do
    __asm__ volatile("mftb %0" : "=r"(tb));
  while ( __builtin_expect((u32)tb == 0, 0) );
  return tb;
}

s64 starship__get_type(starship *ship)
{
  return ship->m_type;
}

s64 starship__get_bus_device(starship *ship)
{
  return *(u64 *)(((u64)ship->m_regs_obj) + 56);
}

s64 starship__init_status(starship *ship)
{
  return (int)ship->m_init_status;
}

s64 starship__v44()
{
  return 0;
}

s64 starship_translate_ea(s64 a1, u64 a2, u64 a3, u64 *a4)
{
  s64 v5;
  u64 v6;

  return ((storage_device *)((s64)(a1)))->translate_ea((u64)(a2), (u64)(a3), (u64 *)(a4), (u64 *)(&v5), (u64 *)(&v6));
}

s64 starship__copy_command_result(starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_error == 0 )
    memcpy_stub((void *)ship->m_result_buf, (const void *)st->m_ea, 544);
  st->m_on_done = 0;
  return 1;
}

unsigned int starship__nor_rw(starship *ship, u64 lsn, u32 nsec, u64 ea, u32 flags, u64 tag, u64 lpar)
{
  volatile starship *v = ship;
  s64 sb;

  if ( (int)dma_buff_map((s64)ship->m_regs_obj, ea, lpar, nsec << 9, &sb) != 0 )
    return 0x2050000;
  v->m_tag = tag;
  v->m_lsn = lsn;
  v->m_nsec = nsec;
  v->m_ea = ea;
  v->m_done = 0;
  v->m_retries = 0;
  v->m_stage = 0;
  v->m_on_done = 0;
  v->m_scenario = 0;
  __lwsync();
  unsigned int result = 0x2030C00;
  if ( flags & 0x80000000UL )
  {
    if ( (int)nor_flash_erase(ship->m_sp_tp_obj, lsn << 9, (u64)nsec << 9, sb, lpar) == 0 )
      result = 0;
  }
  else if ( __builtin_expect(flags & 0x40000000UL, 0) )
  {
    if ( (int)nor_flash_program(ship->m_sp_tp_obj, lsn << 9, (u64)nsec << 9, sb, lpar) == 0 )
      result = 0;
  }
  else if ( !(flags & 8UL) )
    result = 0x2031100;
  else if ( (int)nor_flash_write(ship->m_sp_tp_obj, lsn << 9, (u64)nsec << 9, sb, lpar) == 0 )
    result = 0;
  return result;
}

rw_status starship__emmc_edec_read(starship *ship, s64 lsn, unsigned int nsec, s64 ea, char flags, s64 tag, int a7)
{
  volatile starship *v = ship;
  s64 sb;

  if ( dma_buff_map((s64)ship->m_regs_obj, ea, v->m_lpar, nsec << 9, &sb) != 0 )
    return RW_BAD_REQUEST;
  v->m_tag = tag;
  v->m_lsn = lsn;
  v->m_nsec = nsec;
  v->m_lpar_ea = ea;
  v->m_ea = ea;
  v->m_done = 0;
  v->m_retries = 0;
  v->m_stage = 1;
  v->m_on_done = 0;
  v->m_error = 0;
  v->m_more = 0;
  v->m_1668 = a7;
  v->m_chunk = nsec > 4 ? 4 : nsec;
  v->m_edec_lbn = lsn;
  v->m_edec_num = v->m_chunk;
  v->m_edec_secsize = 512;
  v->m_edec_result = 0;
  v->m_edec_usr_addr = ea;
  v->m_edec_usr_offset = 0;
  v->m_edec_usr_lpar = v->m_lpar;
  v->m_edec_dsc_addr = ea;
  v->m_edec_dsc_offset = 0;
  v->m_edec_dsc_lpar = v->m_lpar;
  v->m_edec_ss_io_count = 0;
  v->m_edec_xts = a7;
  v->m_edec_kind = 0;
  v->m_edec_key = 1;
  v->m_edec_key_slot = 2;
  v->m_edec_done = (u64)&starship__on_edec_done;
  v->m_edec_done_arg = (u64)ship;
  v->m_edec_70 = 0;
  v->m_sb_addr = sb;
  ss2_regs_set_dma_size((s64)ship->m_regs_obj, v->m_ea, v->m_sb_addr);
  u64 write = flags & 8;
  if ( write != 0 )
    return RW_BAD_REQUEST;
  v->m_scenario = 20;
  v->m_edec_enc_or_dec = write;
  ss_cmd_read_dma((ss_cmd *)ship->m_cmd_obj, v->m_ea, lsn, (u16)nsec);
  return RW_OK;
}

unsigned int starship__nand_edec_read(starship *ship, s64 lsn, unsigned int nsec, s64 ea, char flags, s64 tag)
{
  volatile starship *v = ship;
  s64 sb;

  if ( dma_buff_map((s64)ship->m_regs_obj, ea, v->m_lpar, nsec << 9, &sb) != 0 )
    return 0x2050000;
  v->m_tag = tag;
  v->m_lsn = lsn;
  v->m_nsec = nsec;
  v->m_lpar_ea = ea;
  v->m_ea = ea;
  v->m_done = 0;
  v->m_retries = 0;
  v->m_stage = 1;
  v->m_on_done = 0;
  v->m_chunk = nsec > 4 ? 4 : nsec;
  v->m_edec_lbn = lsn;
  v->m_edec_num = v->m_chunk;
  v->m_edec_secsize = 512;
  v->m_edec_result = 0;
  v->m_edec_usr_addr = ea;
  v->m_edec_usr_offset = 0;
  v->m_edec_usr_lpar = v->m_lpar;
  v->m_edec_dsc_addr = 0;
  v->m_edec_dsc_offset = 0;
  v->m_edec_dsc_lpar = v->m_lpar;
  v->m_edec_ss_io_count = 1;
  v->m_edec_xts = 0;
  v->m_edec_kind = 0;
  v->m_edec_key = 1;
  v->m_edec_done = (u64)&starship__on_edec_done;
  v->m_edec_done_arg = (u64)ship;
  v->m_edec_70 = 0;
  v->m_sb_addr = sb;
  ss2_regs_set_dma_size((s64)ship->m_regs_obj, v->m_ea, v->m_sb_addr);
  u64 write = flags & 8;
  if ( write != 0 )
    return 0x2050000;
  v->m_scenario = 7;
  v->m_edec_enc_or_dec = write;
  return ss_cmd_read_dma((ss_cmd *)ship->m_cmd_obj, v->m_ea, lsn, (u16)v->m_chunk);
}

rw_status starship__emmc_rw(starship *ship, s64 lsn, unsigned int nsec, s64 ea, u32 flags, s64 tag)
{
  volatile starship *v = ship;
  s64 sb;

  if ( dma_buff_map((s64)ship->m_regs_obj, ea, v->m_lpar, nsec << 9, &sb) != 0 )
    return RW_BAD_REQUEST;
  v->m_tag = tag;
  v->m_lsn = lsn;
  v->m_nsec = nsec;
  v->m_flags = flags;
  v->m_lpar_ea = ea;
  v->m_ea = ea;
  v->m_done = 0;
  v->m_retries = 0;
  v->m_stage = 1;
  v->m_on_done = 0;
  v->m_error = 0;
  v->m_more = 0;
  v->m_chunk = nsec > 32 ? 32 : nsec;
  ss2_regs_set_dma_size((s64)ship->m_regs_obj, ea, (u32)sb);
  v->m_sb_addr = sb;
  if ( flags & 8UL )
  {
    if ( flags & 0x20000000UL )
    {
      v->m_stage = 17;
      v->m_scenario = 24;
      ss_cmd_8417_count(ship->m_cmd_obj, nsec, 1);
    }
    else
    {
      v->m_scenario = 23;
      ss_cmd_write_dma(ship->m_cmd_obj, ea, lsn, (u16)nsec);
    }
    return RW_OK;
  }
  v->m_scenario = 22;
  __lwsync();
  ss_cmd_read_dma(ship->m_cmd_obj, ea, lsn, (u16)nsec);
  return RW_OK;
}

unsigned int starship__nand_rw(starship *ship, u64 lsn, u32 nsec, u64 ea, u32 flags, u64 tag)
{
  volatile starship *v = ship;
  s64 sb;

  if ( (int)dma_buff_map((s64)ship->m_regs_obj, ea, v->m_lpar, nsec << 9, &sb) != 0 )
    return 0x2050000;
  u32 chip_flag = ship->m_chip_flag;
  v->m_tag = tag;
  v->m_lsn = lsn;
  v->m_nsec = nsec;
  v->m_ea = ea;
  v->m_done = 0;
  v->m_retries = 0;
  v->m_stage = 1;
  v->m_on_done = 0;
  if ( chip_flag == 0 )
    return 0;
  ss2_regs_set_dma_size((s64)ship->m_regs_obj, ea, (u32)sb);
  v->m_sb_addr = sb;
  if ( flags & 8UL )
  {
    v->m_scenario = 3;
    return ss_cmd_write_dma(ship->m_cmd_obj, ea, lsn, (u16)nsec);
  }
  v->m_scenario = 1;
  __lwsync();
  return ss_cmd_read_dma(ship->m_cmd_obj, ea, lsn, (u16)nsec);
}

unsigned int starship__nand_edec_rw(starship *ship, s64 lsn, unsigned int nsec, s64 ea, char flags, s64 tag)
{
  volatile starship *v = ship;
  s64 sb;
  unsigned int result = 0x2050000;

  if ( dma_buff_map((s64)ship->m_regs_obj, ea, v->m_lpar, nsec << 9, &sb) == 0 )
  {
    v->m_tag = tag;
    v->m_lsn = lsn;
    v->m_nsec = nsec;
    v->m_ea = ea;
    v->m_done = 0;
    v->m_retries = 0;
    v->m_stage = 1;
    v->m_on_done = 0;
    v->m_chunk = 0;
    v->m_edec_lbn = lsn;
    v->m_edec_num = nsec;
    v->m_edec_secsize = 512;
    v->m_edec_result = 0;
    v->m_edec_usr_addr = v->m_ea;
    v->m_edec_usr_offset = 0;
    v->m_edec_usr_lpar = v->m_lpar;
    v->m_edec_dsc_addr = 0;
    v->m_edec_dsc_offset = 0;
    v->m_edec_dsc_lpar = v->m_lpar;
    v->m_edec_ss_io_count = 1;
    v->m_edec_xts = 0;
    v->m_edec_64 = 32;
    v->m_edec_ss_sb_addr = ss2_regs_buffer_io_base((s64)ship->m_regs_obj);
    v->m_edec_kind = 0;
    result = 0;
    if ( ship->m_chip_flag != 0 )
    {
      ss2_regs_set_dma_size((s64)ship->m_regs_obj, ea, (u32)sb);
      v->m_sb_addr = sb;
      u64 write = flags & 8;
      if ( write != 0 )
      {
        v->m_scenario = 8;
        v->m_edec_enc_or_dec = 1;
        v->m_edec_key = 1;
        result = ss_cmd_write_dma(ship->m_cmd_obj, ea, lsn, (u16)nsec);
      }
      else
      {
        v->m_scenario = 7;
        v->m_edec_enc_or_dec = write;
        v->m_edec_key = 1;
        result = ss_cmd_read_dma(ship->m_cmd_obj, ea, lsn, (u16)nsec);
      }
    }
  }
  return result;
}

starship::~starship()
{
  if ( m_cmd_obj != 0 )
    delete m_cmd_obj;
  if ( m_proto_obj != 0 )
    delete m_proto_obj;
  if ( m_sp_tp_obj != 0 )
    delete m_sp_tp_obj;
  if ( m_regs_obj != 0 )
    delete m_regs_obj;
  sw_timer_fini(m_timeout_timer);
}

int starship__confirm_request(starship *ship, u64 tag)
{
  spin_lock *lock = (spin_lock *)&ship->m_intr_lock;
  u64 running_tag;
  u8 running;

  {
    spin_lock::guard g(lock);
    running_tag = ship->m_running_tag;
    running = ship->m_running;
  }
  if ( running == 0 || tag != running_tag )
    return -6;
  for ( ;; )
  {
    u64 now_tag;
    {
      spin_lock::guard g(lock);
      now_tag = ship->m_running_tag;
      running = ship->m_running;
    }
    if ( running == 0 || running_tag != now_tag )
      return 0;
    long end = starship_tb() + 16000 * ship->m_tb_per_usec;
    __asm__ volatile("mr 1,1");
    while ( end > starship_tb() )
      ;
    __asm__ volatile("mr 2,2");
  }
}

int starship__abort_request(starship *ship, u64 tag)
{
  spin_lock::guard g((spin_lock *)&ship->m_intr_lock);

  if ( ship->m_slots[ship->m_queue_head].m_state == STARSHIP_SLOT_FREE )
    goto none;
  int found = 0;
  u32 hit = 0;
  u32 last = 0;
  u32 i = ship->m_queue_head;
  for ( int n = 16; n != 0; n-- )
  {
    if ( ship->m_slots[i].m_state == STARSHIP_SLOT_FREE )
      break;
    last = i;
    if ( ship->m_slots[i].m_tag == tag )
    {
      if ( ship->m_slots[i].m_state == STARSHIP_SLOT_QUEUED )
      {
        hit = i;
        found = 1;
      }
      else if ( ship->m_slots[i].m_state == STARSHIP_SLOT_RUNNING )
      {
        ship->m_running = 1;
        ship->m_running_tag = tag;
        return -9;
      }
    }
    i = i + 1 > 15 ? 0 : i + 1;
  }
  if ( !found )
    goto none;
  memset_stub((void *)&ship->m_slots[hit], 0, sizeof(starship_slot));
  ship->m_slots[hit].m_state = last == hit ? STARSHIP_SLOT_FREE : STARSHIP_SLOT_ABORTED;
  return 0;
none:
  return -6;
}

s64 starship__construct(starship *ship, s64 a2, s64 a3, s64 a4, s64 a5)
{
  char *m_timeout_timer;
  s64 v11;
  s64 v12;
  s64 v14;
  u64 v15;
  s64 v16;
  s64 v17;
  s64 v18;
  s64 v20;
  s64 v21;
  s64 v24;
  s64 v25;
  u64 v27;
  u64 *v28;
  u64 v30;
  u64 m_encdec_dev;
  u64 m_regs_obj;
  unsigned int v33;
  s64 result;
  u64 v35;
  const char *v36;
  const char *v37;
  u64 v38;
  u64 v39;

  m_timeout_timer = ship->m_timeout_timer;
  v11 = 0;
  v12 = (**(s64 (***)(s64))(*(u64 *)a4 + 224LL))(a4);
  storage_mirror_device__ctor((s64)(ship), (s64)(a2), (s64)(a3), (s64)(v12));
  v14 = ((u64)&starship__on_timeout);
  *(u64 *)ship = ((u64)(u64)g_35e6e8);
  ship->m_encdec_dev = a4;
  (sw_timer_init((void *)((s64)m_timeout_timer), 0, (void (*)())(v14), (void *)((s64)ship)), 0);
  ship->m_type = a5;
  ship->m_intr_lock = 0;
  v15 = (s64)get_ioif();
  v16 = 16;
  ship->m_ioif = v15;
  ship->m_regs_obj = 0;
  ship->m_timer = (u64)m_timeout_timer;
  ship->m_cmd_obj = 0;
  ship->m_proto_obj = 0;
  ship->m_sp_tp_obj = 0;
  do
  {
    v17 = 88LL * (unsigned int)v11++;
    *(u32 *)&ship->m_queue_area[v17 + 504] = 1;
    --v16;
  }
  while ( v16 != 0 );
  ship->m_queue_head = 0;
  v18 = (s64)loader_params();
  v20 = (u8)(s64)loader_param_get((loader_param_table *)(v18), (const char *)(((u64)"be.0.tb_clk")), (u64 *)(&v38));
  if ( (u32)v20 != 0 )
    ship->m_tb_per_usec = v38 / 0xF4240;
  else
    ship->m_tb_per_usec = 16;
  v21 = (s64)loader_params();
  if ( (u8)(s64)loader_param_get((loader_param_table *)(v21), (const char *)(((u64)"sys.flash.boot")), (u64 *)(&v39)) != 0 )
    ship->m_flash_boot = v39;
  else
    ship->m_flash_boot = 0;
  v24 = ((u64)(&std::nothrow));
  v25 = (s64)operator new((unsigned long)(224), std::nothrow);
  v27 = v25;
  if ( v25 == 0 )
  {
    v37 = "new SB_Starship memory shortage";
    ship->m_regs_obj = 0;
    abend((const char *)(v37));
  }
  new ((void *)v25) ss2_regs((s64)(ship->m_ioif), 9, 0, (s64)(ship->m_state));
  ship->m_regs = v27;
  ship->m_fw_revision = 0;
  ship->m_self = (u64)ship;
  ship->m_regs_obj = (ss2_regs *)(v27);
  ship->m_running_tag = 0;
  ship->m_running = 0;
  ship->m_corrected = 0;
  ship->m_timer_armed = 0;
  ship->m_nor_timer_armed = 0;
  ship->m_edec_timer_armed = 0;
  ship->m_more = 0;
  ship->m_flash_type = 1;
  ship->m_lock_held = 0;
  ship->m_edec_pending = 0;
  ship->m_1f4b = 1;
  ship->m_emmc_error01 = 0;
  ship->m_emmc_moni_error2 = 0;
  ship->m_emmc_error34 = 0;
  ship->m_1f37 = 0;
  ship->m_fw_revision_1 = 0;
  ship->m_fw_revision_2 = 0;
  ship->m_fw_revision_3 = 0;
  ship->m_fw_revision_4 = 0;
  ship->m_fw_revision_5 = 0;
  ship->m_fw_revision_6 = 0;
  ship->m_fw_revision_7 = 0;
  ship->m_1f30 = 0;
  ship->m_1f31 = 0;
  ship->m_1f32 = 0;
  ship->m_1f33 = 0;
  ship->m_1f34 = 0;
  ship->m_1f35 = 0;
  ship->m_1f36 = 0;
  ship->m_option_info0 = 0;
  ship->m_1f47 = 0;
  ship->m_option_info1 = 0;
  ship->m_1f3a = 0;
  ship->m_1f3b = 0;
  ship->m_1f3c = 0;
  ship->m_1f3d = 0;
  ship->m_1f3e = 0;
  ship->m_1f3f = 0;
  ship->m_1f40 = 0;
  ship->m_1f41 = 0;
  ship->m_1f42 = 0;
  ship->m_1f43 = 0;
  ship->m_1f44 = 0;
  ship->m_1f45 = 0;
  ship->m_1f46 = 0;
  v28 = (u64 *)(s64)operator new((unsigned long)(32), std::nothrow);
  v30 = (u64)v28;
  if ( v28 == 0 )
  {
    v36 = "new sp_tp(Spansion TP) memory shortage";
    ship->m_sp_tp_obj = 0;
    abend((const char *)(v36));
  }
  m_encdec_dev = ship->m_encdec_dev;
  *v28 = ((u64)ship->m_regs_obj);
  m_regs_obj = ((u64)ship->m_regs_obj);
  *(u32 *)(v30 + 28) = 0;
  *(u64 *)(v30 + 8) = m_encdec_dev;
  *(u64 *)(v30 + 16) = ship->m_state;
  ship->m_sp_tp = v30;
  ship->m_regs_ok = 1;
  *(u8 *)(v30 + 24) = 1;
  ship->m_sp_tp_obj = (nor_dev *)(v30);
  v33 = ss2_ctrl_init((s64)(m_regs_obj));
  ship->m_init_status = v33;
  if ( v33 != 0 )
  {
    v35 = ((u64)ship->m_regs_obj);
    if ( v35 != 0 )
      (**(void (***)(void))(*(u64 *)v35 + 8LL))();
    ship->m_regs_ok = 0;
    ship->m_regs_obj = 0;
  }
  result = ((encdec_device *)ship->m_encdec_dev)->create_region_104(*(u64 *)(((u64)ship->m_regs_obj) + 120), 0x20000u);
  if ( *(u64 *)((u64)ship->m_manager + 3984) == 1 )
  {
    ((storage_device *)ship)->create_vflash();
    return 0;
  }
  return result;
}

s64 starship__on_identify(starship *ship)
{
  char *state;
  u64 m_ea;
  u64 v5;
  u8 *p_m_fw_revision;
  s64 v7;
  s64 v8;
  u8 v9;
  u8 v10;
  s64 v11;
  s64 i;
  int v13;
  unsigned int v14;
  s64 v15;
  s64 v16;
  s64 v17;
  int v18;
  int v19;
  u8 v20[104];

  state = ship->m_state;
  ship->m_on_done = 0;
  if ( ship->m_error != 0 )
    return 1;
  m_ea = ship->m_ea;
  v5 = m_ea + 28;
  (s64)memset_stub((void *)(v20), 0, 84);
  p_m_fw_revision = &ship->m_fw_revision;
  v7 = 4;
  v8 = 0;
  do
  {
    v9 = *(u8 *)(v5 + v8 + 1);
    v20[v8] = v9;
    p_m_fw_revision[v8] = v9;
    v10 = *(u8 *)(v8 + v5);
    v20[v8 + 1] = v10;
    p_m_fw_revision[v8 + 1] = v10;
    v8 += 2;
    --v7;
  }
  while ( v7 != 0 );
  state[2344] = *(u8 *)(m_ea + 36);
  state[2345] = *(u8 *)(m_ea + 37);
  (s64)memset_stub((void *)(v20), 0, 84);
  v11 = 0;
  for ( i = 4; i != 0; --i )
  {
    v20[v11] = *(u8 *)(v11 + v5 + 1);
    v20[v11 + 1] = *(u8 *)(v11 + v5);
    v11 += 2;
  }
  ((storage_device *)((s64)(ship)))->set_n_blocks((s64)(*(u16 *)(m_ea + 4) + (*(u16 *)(m_ea + 6) << 16) - 512));
  ((storage_device *)((s64)(ship)))->set_blk_size(512);
  v13 = ss2_regs_chip_id((s64)(*((u64 *)state + 37)));
  v14 = 0;
  if ( (unsigned int)(v13 - 16777473) > 1 )
    v14 = (((v13 ^ 0x1000201) >> 31) - (((v13 ^ 0x1000201) >> 31) ^ v13 ^ 0x1000201u)) >> 31;
  v15 = 0;
  *(u32 *)(*((u64 *)state + 41) + 5640LL) = v14;
  v16 = 16;
  *((u32 *)state + 574) = 0;
  *((u32 *)state + 575) = 0;
  do
  {
    v17 = v15 + m_ea;
    v18 = *(u8 *)(v15 + m_ea + 38);
    v15 += 2;
    if ( v18 != 255 )
      *((u32 *)state + 574) += v18;
    v19 = *(u8 *)(v17 + 39);
    if ( v19 != 255 )
      *((u32 *)state + 575) += v19;
    --v16;
  }
  while ( v16 != 0 );
  return 1;
}

int starship__on_test_read(starship *ship)
{
  starship_state *st = (starship_state *)ship->m_state;
  if ( st->m_error != 0 )
  {
    if ( st->m_err_status == 8193 )
    {
      st->m_on_done = 0;
      console_puts(" TEST: End.\n");
      return 1;
    }
    console_puts(" TEST: Read lsn:0x");
    g_console.set_base(16);
    put_long(st->m_lsn);
    console_puts(" num:0x");
    put_long(st->m_nsec);
    console_puts(" SS2 status:0x");
    g_console.set_base(16);
    put_long(st->m_last_status);
    console_puts("\n");
  }
  starship *self = (starship *)st->m_self;
  u64 lsn = st->m_lsn + st->m_nsec;
  ss2_regs *regs = self->m_regs_obj;
  u32 bus = regs->m_buffer_bus;
  u64 buf = regs->m_buffer;
  self->m_tag = *(u64 *)&st->m_unused_70;
  self->m_lsn = lsn;
  self->m_nsec = 1;
  self->m_ea = buf;
  self->m_done = 0;
  self->m_retries = 0;
  self->m_stage = 1;
  self->m_on_done = (u64)&starship__on_test_read;
  self->m_sb_addr = bus;
  self->m_scenario = 1;
  ss2_regs_set_dma_size((s64)regs, buf, bus);
  __lwsync();
  int rc = ss_cmd_read_dma(self->m_cmd_obj, buf, lsn, 1);
  if ( rc != 0 )
  {
    st->m_error = 0x2050000;
    st->m_on_done = 0;
    return 1;
  }
  if ( ((st->m_lsn + st->m_nsec) & 0x1FF) != 0 )
    return rc;
  console_puts(" TEST: Current Read :0x");
  g_console.set_base(16);
  put_long(st->m_lsn + st->m_nsec);
  console_puts("\n");
  return 0;
}

rw_status starship__emmc_edec_write(starship *ship, s64 lsn, unsigned int nsec, s64 ea, u32 flags, s64 tag, int a7)
{
  volatile starship *v = ship;
  s64 sb;

  if ( dma_buff_map((s64)ship->m_regs_obj, ea, v->m_lpar, nsec << 9, &sb) != 0 )
    return RW_BAD_REQUEST;
  u64 buffer = ((ss2_regs *)ship->m_regs_obj)->m_buffer;
  v->m_tag = tag;
  v->m_lsn = lsn;
  v->m_nsec = nsec;
  v->m_lpar_ea = ea;
  v->m_ea = ea;
  v->m_done = 0;
  v->m_retries = 0;
  v->m_stage = 7;
  v->m_on_done = 0;
  v->m_error = 0;
  v->m_more = 0;
  v->m_1668 = a7;
  v->m_chunk = nsec > 4 ? 4 : nsec;
  v->m_edec_lbn = lsn;
  v->m_edec_num = v->m_chunk;
  v->m_edec_secsize = 512;
  v->m_edec_result = 0;
  v->m_edec_usr_addr = ea;
  v->m_edec_usr_offset = 0;
  v->m_edec_usr_lpar = v->m_lpar;
  v->m_edec_dsc_addr = buffer;
  v->m_edec_dsc_offset = 0;
  v->m_edec_dsc_lpar = 0;
  v->m_edec_ss_io_count = 0;
  v->m_edec_xts = a7;
  v->m_edec_kind = 0;
  v->m_edec_key = 1;
  v->m_edec_key_slot = 2;
  v->m_edec_done = (u64)&starship__on_edec_done;
  v->m_edec_done_arg = (u64)ship;
  v->m_edec_70 = 0;
  v->m_sb_addr = sb;
  v->m_1664 = 0;
  if ( !(flags & 8UL) )
    return RW_BAD_REQUEST;
  if ( flags & 0x20000000UL )
    v->m_scenario = 25;
  else
    v->m_scenario = 21;
  v->m_edec_enc_or_dec = 1;
  v->m_edec_pending = 1;
  if ( ((encdec_device *)v->m_encdec)->queue_storage((encdec_request *)&ship->m_edec_usr_addr) == 0 )
    return RW_OK;
  v->m_edec_kind = 2;
  (void)v->m_self;
  volatile starship_state *st = (starship_state *)ship->m_state;
  if ( st->m_edec_timer_armed != 0 )
    return RW_OK;
  st->m_timer_list = (u64)patac_cpu_timers();
  u64 *timer = (u64 *)st->m_timer;
  u64 tb = starship_tb();
  u64 ticks = st->m_tb_per_usec * 2000;
  void *list = (void *)st->m_timer_list;
  void *t = (void *)st->m_timer;
  *timer = tb + ticks;
  timer_list_add(list, t);
  st->m_edec_timer_armed = 1;
  return RW_OK;
}

rw_status starship__nor_edec_read(starship *ship, s64 lsn, unsigned int nsec, s64 ea, s64 flags, s64 tag)
{
  volatile starship *v = ship;
  s64 sb;

  if ( dma_buff_map((s64)ship->m_regs_obj, ea, v->m_lpar, nsec << 9, &sb) != 0 )
    return RW_BAD_REQUEST;
  v->m_tag = tag;
  v->m_lsn = lsn;
  v->m_nsec = nsec;
  v->m_ea = ea;
  v->m_done = 0;
  v->m_retries = 0;
  v->m_stage = 1;
  v->m_on_done = 0;
  v->m_chunk = 0;
  v->m_edec_lbn = lsn;
  v->m_edec_num = nsec;
  v->m_edec_secsize = 512;
  v->m_edec_result = 0;
  v->m_edec_usr_addr = v->m_ea;
  v->m_edec_usr_offset = 0;
  v->m_edec_usr_lpar = v->m_lpar;
  v->m_edec_dsc_addr = 0;
  v->m_edec_dsc_offset = 0;
  v->m_edec_dsc_lpar = 0;
  v->m_edec_ss_io_count = 2;
  v->m_edec_xts = 0;
  v->m_edec_64 = 0;
  v->m_edec_ss_sb_addr = ss2_regs_io_base((s64)v->m_regs);
  v->m_edec_ss_sb_addr += v->m_lsn * v->m_edec_secsize;
  v->m_edec_kind = 0;
  v->m_scenario = 16;
  v->m_edec_enc_or_dec = 1;
  v->m_edec_key = 1;
  v->m_edec_dsc_lpar = 0;
  v->m_edec_kind = 1;
  v->m_edec_done = (u64)&starship__on_nor_edec_done;
  v->m_edec_done_arg = (u64)ship;
  if ( ((encdec_device *)v->m_encdec)->queue_storage((encdec_request *)&ship->m_edec_usr_addr) == 0 )
    return RW_OK;
  v->m_edec_kind = 2;
  volatile starship_state *st = (starship_state *)ship->m_state;
  if ( st->m_edec_timer_armed != 0 )
    return RW_OK;
  st->m_timer_list = (u64)patac_cpu_timers();
  u64 *timer = (u64 *)st->m_timer;
  u64 tb = starship_tb();
  u64 ticks = st->m_tb_per_usec * 2000;
  void *list = (void *)st->m_timer_list;
  void *t = (void *)st->m_timer;
  *timer = tb + ticks;
  timer_list_add(list, t);
  st->m_edec_timer_armed = 1;
  return RW_OK;
}

s64 starship__issue_rw(starship *ship, s64 lsn, unsigned int nsec, s64 ea, s64 real, unsigned int flags, s64 tag, s64 lpar)
{
  u64 m_proto;
  unsigned int m_flash_type;
  int v12;
  int v14;
  int v15;
  ss_cmd *m_cmd_obj;

  ship->m_tag = tag;
  ship->m_lpar = lpar;
  m_proto = ship->m_proto;
  ship->m_lsn = lsn + 512;
  ship->m_nsec = nsec;
  ship->m_flags = flags;
  m_flash_type = ship->m_flash_type;
  *(u8 *)(m_proto + 88) = 0;
  if ( m_flash_type == 2 )
  {
    ship->m_20b8 = 0;
    if ( (flags & 8) != 0 )
      v14 = starship__nor_rw(ship, (s64)(lsn), (s64)(nsec), (s64)(ea), (int)(flags), (s64)(tag), (s64)(lpar));
    else
      v14 = starship__nor_edec_read(ship, (s64)(lsn), (int)(nsec), (s64)(ea), (s64)((unsigned int)flags), (s64)(tag));
  }
  else if ( ship->m_flash_type == 3 )
  {
    if ( (int)flags < 0 )
    {
      if ( nsec > 0xFFFF )
        goto LABEL_4;
      m_cmd_obj = (ss_cmd *)((u64)ship->m_cmd_obj);
      ship->m_tag = tag;
      ship->m_nsec = 0;
      ship->m_done = 0;
      ship->m_stage = 5;
      ship->m_on_done = 0;
      ship->m_scenario = 11;
      v14 = ss_cmd_erase((ss_cmd *)(m_cmd_obj), (int)(lsn + 512), (s16)(nsec));
    }
    else
    {
      v15 = flags;
      if ( (flags & 0x40000000) != 0 )
        v15 = flags | 8;
      if ( (v15 & 4) != 0 )
      {
        if ( (v15 & 8) != 0 )
          v14 = starship__emmc_edec_write(ship, (s64)(lsn + 512), (unsigned int)(nsec), (s64)(ea), (int)(v15), (s64)(tag), 1);
        else
          v14 = starship__emmc_edec_read(ship, (s64)(lsn + 512), (unsigned int)(nsec), (s64)(ea), (char)(v15), (s64)(tag), 1);
      }
      else
      {
        v14 = starship__emmc_rw(ship, (s64)(lsn + 512), (unsigned int)(nsec), (s64)(ea), (int)(v15), (s64)(tag));
      }
    }
  }
  else
  {
    if ( (flags & 0xC0000000) != 0 )
    {
LABEL_4:
      v12 = 33882112;
LABEL_5:
      starship__on_complete((s64)(ship), ship, (int)(v12));
      return 0;
    }
    if ( (flags & 4) != 0 )
    {
      if ( (flags & 8) != 0 )
        v14 = starship__nand_edec_rw(ship, (s64)(lsn + 512), (int)(nsec), (s64)(ea), (char)(flags), (s64)(tag));
      else
        v14 = starship__nand_edec_read(ship, (s64)(lsn + 512), (unsigned int)(nsec), (s64)(ea), (char)(flags), (s64)(tag));
    }
    else
    {
      v14 = starship__nand_rw(ship, (s64)(lsn + 512), (int)(nsec), (s64)(ea), (char)(flags), (s64)(tag));
    }
  }
  v12 = v14;
  if ( v14 != 0 )
    goto LABEL_5;
  return 0;
}

s64 starship__on_complete(s64 result, starship *ship, int err)
{
  s64 v3;
  starship *v6;
  char *state;
  s64 v8;
  u64 v9;
  u64 v10;
  u64 v11;
  u64 v12;
  s64 v13;
  void *v15;
  int i;
  char *v22;
  int v23;
  u64 v24;
  u64 m_lsn;

  v6 = (starship *)result;
  state = ship->m_state;
  if ( err != 0 )
  {
    if ( *(u32 *)(result + 8088) == 2 )
    {
      v12 = 0;
      m_lsn = ship->m_lsn;
      v8 = err;
      LODWORD(m_lsn) = (u32)m_lsn << 16;
      v9 = ((u64)ship->m_nsec << 32) & 0xFFFF00000000LL | m_lsn | WORD2(ship->m_lsn);
      v11 = ((u64)ship->m_20b8 << 32) & 0xFFFF00000000LL;
      v10 = ((u64)ship->m_flags << 48)
          | ((u64)HIWORD(ship->m_flags) << 32)
          | ((u64)*(u16 *)(ship->m_sp_tp + 30) << 16);
    }
    else
    {
      v8 = err;
      if ( *(u8 *)(ship->m_proto + 88) != 0 )
      {
        v9 = ((u64)*(u16 *)(ship->m_proto + 52) << 16)
           | ((u64)*(u16 *)(ship->m_proto + 48) << 48)
           | ((u64)*(u16 *)(ship->m_proto + 50) << 32)
           | *(u16 *)(ship->m_proto + 54);
        v10 = ((u64)*(u16 *)(*((u64 *)state + 38) + 60LL) << 16)
            | ((u64)*(u8 *)(*((u64 *)state + 38) + 62LL) << 8)
            | ((u64)*(u16 *)(*((u64 *)state + 38) + 56LL) << 48)
            | ((u64)*(u16 *)(*((u64 *)state + 38) + 58LL) << 32)
            | *(u8 *)(*((u64 *)state + 38) + 63LL);
        v11 = ((u64)ship->m_err_status << 32) & 0xFFFF00000000LL
            | ((u64)ship->m_err_intreg << 48)
            | ship->m_emmc_error01;
        v12 = ((u64)ship->m_emmc_moni_error2 << 32) | ship->m_emmc_error34;
      }
      else
      {
        v24 = ship->m_lsn;
        LODWORD(v24) = (u32)v24 << 16;
        v9 = ((u64)ship->m_nsec << 32) & 0xFFFF00000000LL | v24 | WORD2(ship->m_lsn);
        v10 = ((u64)HIWORD(ship->m_flags) << 32) | ((u64)ship->m_flags << 48) | 0xFF;
        v11 = (s64)err << 32;
        v12 = 0;
      }
    }
    v13 = *((u64 *)(u64)g_373e48);
    if ( v13 != 0 )
      hv_log__write((u64)(v13), 227, 24, (u64)(v9), (u64)(v10), (u64)(v11), (u64)(v12));
    console_puts("FLASH Memory (SS2) on_complete: Lsn:0x");
    v15 = ((void *)((u64)&g_console));
    g_console.set_base(16);
    put_long(*((u64 *)state + 2));
    console_puts(" Num:0x");
    g_console.set_base(16);
    put_long(*((unsigned int *)state + 6));
    console_puts(" Buf:0x");
    g_console.set_base(16);
    put_long(*((u64 *)state + 5));
    console_puts(" Scn:0x");
    g_console.set_base(16);
    put_long(*((int *)state + 19));
    console_puts(" Err:0x");
    g_console.set_base(16);
    put_long(v8);
    console_puts("\n");
  }
  *((u32 *)state + 20) = 0;
  *((u32 *)state + 19) = 0;
  if ( state[144] != 0 && *((u64 *)state + 17) == *((u64 *)state + 14) )
  {
    state[144] = 0;
  }
  else
  {
    *((u32 *)state + 611) = *(u32 *)(*(u64 *)(v3 - 28544 + 1576) + 12LL);
    state[2448] = 1;
    ((storage_device *)((s64)(v6)))->on_complete((s64)(*((u64 *)state + 14)), (s64)(err));
    state[2448] = 0;
  }
  *(u32 *)&state[88 * *((unsigned int *)state + 570) + 872] = 1;
  for ( i = *((u32 *)state + 570); ; *(u32 *)&state[88 * i + 872] = 1 )
  {
    if ( (unsigned int)++i > 0xF )
      i = 0;
    if ( *(u32 *)&state[88 * i + 872] != 3 )
      break;
  }
  if ( *(u32 *)&state[88 * i + 872] != 1 )
  {
    *((u32 *)state + 570) = i;
    v22 = &state[88 * i];
    *(u32 *)&state[88 * *((unsigned int *)state + 570) + 872] = 2;
    v23 = *((u32 *)v22 + 219);
    if ( v23 == 1 )
    {
      *((u64 *)state + 290) = *((u64 *)v22 + 117);
      return starship__issue_rw((starship *)(v6), (s64)(*((u64 *)v22 + 113)), (unsigned int)(*((u32 *)v22 + 228)), (s64)(*((u64 *)v22 + 115)), (s64)(*((u64 *)v22 + 117)), (int)(*((u32 *)v22 + 232)), (s64)(*((u64 *)v22 + 111)), (s64)(*((u64 *)v22 + 112)));
    }
    else if ( v23 == 2 )
    {
      return starship__exec_command((starship *)(v6), (unsigned int)(*((u32 *)v22 + 226)), (s64)(*((u64 *)v22 + 114)), (unsigned int)(*((u32 *)v22 + 232)), (s64 *)(*((s64 **)v22 + 115)), (s64)(*((u64 *)v22 + 117)), (unsigned int)(*((u32 *)v22 + 238)), (u16 *)(*((u16 **)v22 + 118)), (s64)(*((u64 *)v22 + 111)), (s64)(*((u64 *)v22 + 112)));
    }
  }
  return result;
}

s64 starship__exec_command(starship *ship, unsigned int a2, s64 a3, unsigned int a4, s64 *a5, s64 a6, unsigned int a7, u16 *a8, s64 a9, s64 a10)
{
  u64 m_proto;
  int v16;
  int v17;
  s64 v18;
  ss_cmd *v19;
  ss_cmd *m_cmd_obj;
  s64 v21;
  u8 *p_m_cmd_a2;
  u8 v24;
  u8 v25;
  u8 v26;
  u8 v27;
  u8 v28;
  char v29;
  u8 v30;
  u8 v31;
  u8 v32;
  u8 v33;
  char v34;
  char v35;
  u16 m_cmd_a2_dir;
  unsigned int v37;
  unsigned int v38;
  u8 *p_m_cmd_a7;
  u8 v40;
  u8 v41;
  u8 v42;
  u8 v43;
  u8 v44;
  u8 v45;
  u8 v46;
  u8 v47;
  u8 v48;
  u8 v49;
  char v50;
  char v51;
  char v52;
  u8 v53;
  u8 v54;
  u8 v55;
  u8 v56;
  u8 v57;
  u8 v58;
  u8 v59;
  u16 m_cmd_a7_dir;
  unsigned int v61;
  unsigned int v62;
  u64 v64;
  u64 v65;
  unsigned int v66;
  u64 v67;
  u64 m_regs_obj;
  u64 v69;
  unsigned int v70;
  u64 v72;
  ss_cmd *v73;
  int v74;
  u16 v75;
  unsigned int v76;
  void *v78;
  s64 v82;
  unsigned int v83;
  int v84;
  s64 v85;
  unsigned int v86;
  int v87;
  s16 v88;
  u64 m_regs;
  s16 v90;
  u64 v91;
  int v92;
  int v93;
  u32 v94[6];

  ship->m_tag = a9;
  ship->m_real_addr = (u64)a8;
  ship->m_lpar = a10;
  m_proto = ship->m_proto;
  ship->m_lsn = 0;
  ship->m_nsec = 0;
  *(u8 *)(m_proto + 88) = 0;
  ship->m_flags = a2;
  if ( a2 == 165 )
  {
    m_cmd_obj = (ss_cmd *)((u64)ship->m_cmd_obj);
    ship->m_tag = a9;
    ship->m_nsec = 0;
    ship->m_done = 0;
    ship->m_stage = 5;
    ship->m_on_done = 0;
    ship->m_scenario = 11;
    v16 = ss_cmd_51((ss_cmd *)(m_cmd_obj));
    goto LABEL_14;
  }
  if ( a2 <= 0xA5 )
  {
    if ( a2 == 162 )
    {
      if ( a4 <= 0x13 )
        goto LABEL_7;
      p_m_cmd_a2 = &ship->m_cmd_a2;
      v24 = *((u8 *)a5 + 1);
      v25 = *((u8 *)a5 + 2);
      v26 = *((u8 *)a5 + 3);
      ship->m_cmd_a2 = *(u8 *)a5;
      ship->m_1f4d = v24;
      ship->m_1f4e = v25;
      ship->m_1f4f = v26;
      v27 = *((u8 *)a5 + 6);
      v28 = *((u8 *)a5 + 7);
      *(u16 *)&ship->m_1f50 = *((u16 *)a5 + 2);
      ship->m_1f52 = v27;
      ship->m_1f53 = v28;
      v29 = *((u8 *)a5 + 9);
      v30 = *((u8 *)a5 + 10);
      v31 = *((u8 *)a5 + 11);
      HIBYTE(ship->m_cmd_a2_08) = *((u8 *)a5 + 8);
      LOBYTE(ship->m_cmd_a2_08) = v29;
      ship->m_1f56 = v30;
      ship->m_1f57 = v31;
      v32 = *((u8 *)a5 + 14);
      v33 = *((u8 *)a5 + 15);
      ship->m_cmd_a2_dir = *((u16 *)a5 + 6);
      ship->m_1f5a = v32;
      ship->m_1f5b = v33;
      v34 = *((u8 *)a5 + 18);
      v35 = *((u8 *)a5 + 19);
      HIWORD(ship->m_cmd_a2_len) = *((u16 *)a5 + 8);
      BYTE2(ship->m_cmd_a2_len) = v34;
      LOBYTE(ship->m_cmd_a2_len) = v35;
      if ( (ship->m_cmd_a2_dir == 1 || ship->m_cmd_a2_dir == 2) && a7 != 0 && a8 == 0 )
      {
        v16 = 33882112;
        goto LABEL_15;
      }
      m_cmd_a2_dir = ship->m_cmd_a2_dir;
      v37 = 12;
      ship->m_nsec = ship->m_cmd_a2_len >> 9;
      ship->m_result_buf = (u64)a5;
      ship->m_done = 0;
      ship->m_ea = (u64)a8;
      if ( m_cmd_a2_dir != 3 )
      {
        v37 = 13;
        if ( m_cmd_a2_dir != 1 )
          v37 = (m_cmd_a2_dir != 2) + 14;
      }
      ship->m_scenario = v37;
      v38 = 1;
      if ( m_cmd_a2_dir != 3 )
      {
        if ( m_cmd_a2_dir == 1 || (v38 = 5, m_cmd_a2_dir == 2) )
          v38 = 4;
      }
      ship->m_stage = v38;
      if ( m_cmd_a2_dir == 3
        && ((v85 = (**(s64 (***)(starship *))(*(u64 *)ship + 224))(ship),
             ((iosys_device *)v85)->has_ea((u64)(a6)) == 0)
         || ((iosys_device *)v85)->has_ea((u64)(a6 + *((unsigned int *)p_m_cmd_a2 + 4) - 1)) == 0
          ? (v86 = 0)
          : (v86 = ((iosys_device *)v85)->bus_of((u64)(a10), (u64)(a6))),
            ss2_regs_set_dma_size((s64)(((u64)ship->m_regs_obj)), (s64)(a6), (int)(v86)),
            v87 = *((u16 *)p_m_cmd_a2 + 6),
            ship->m_sb_addr = v86,
            v87 == 3) )
      {
        v16 = ss_cmd_issue((ss_cmd *)(((u64)ship->m_cmd_obj)), (s64)(a6), (s64)(p_m_cmd_a2));
      }
      else
      {
        v16 = ss_cmd_issue((ss_cmd *)(((u64)ship->m_cmd_obj)), (s64)(a8), (s64)(p_m_cmd_a2));
      }
    }
    else
    {
      if ( a2 <= 0xA2 )
      {
        if ( a2 == 49 )
        {
          v21 = 0;
          starship__on_complete((s64)(ship), ship, 0);
          return v21;
        }
        goto LABEL_7;
      }
      if ( a2 == 163 )
      {
        if ( a7 <= 0x1FF || a8 == 0 )
          goto LABEL_7;
        if ( ship->m_flash_type == 3 )
        {
          v21 = 0;
          (s64)memset_stub((void *)(a8), 0, 544);
          v88 = ss2_regs_read_44040((s64)(ship->m_regs));
          m_regs = ship->m_regs;
          a8[2] = v88;
          v90 = ss2_regs_read_44042((s64)(m_regs));
          v91 = ship->m_regs;
          a8[3] = v90;
          a8[14] = ss2_regs_read_44016((s64)(v91));
          starship__on_complete((s64)(ship), ship, 0);
          return v21;
        }
        m_regs_obj = ((u64)ship->m_regs_obj);
        v69 = *(u64 *)(m_regs_obj + 120);
        v70 = *(u32 *)(m_regs_obj + 128);
        ss2_regs_set_dma_size((s64)(m_regs_obj), (s64)(v69), (int)(v70));
        v72 = ((u64)&starship__copy_command_result);
        ship->m_tag = a9;
        ship->m_nsec = 1;
        v73 = (ss_cmd *)((u64)ship->m_cmd_obj);
        ship->m_done = 0;
        ship->m_ea = v69;
        ship->m_sb_addr = v70;
        ship->m_stage = 4;
        ship->m_on_done = v72;
        ship->m_result_buf = (u64)a8;
        ship->m_scenario = 2;
        v16 = ss_cmd_identify((ss_cmd *)(v73), (s64)(v69));
      }
      else
      {
        if ( a4 <= 0xB )
          goto LABEL_7;
        v17 = *((u32 *)a5 + 2);
        v18 = *a5;
        ship->m_tag = a9;
        ship->m_nsec = 0;
        ship->m_done = 0;
        ship->m_stage = 5;
        v19 = (ss_cmd *)((u64)ship->m_cmd_obj);
        ship->m_on_done = 0;
        ship->m_scenario = 11;
        v16 = ss_cmd_erase((ss_cmd *)(v19), (int)(v18), (s16)(v17));
      }
    }
    goto LABEL_14;
  }
  if ( a2 == 167 )
  {
    if ( a4 <= 0x1F )
      goto LABEL_7;
    p_m_cmd_a7 = &ship->m_cmd_a7;
    v40 = *((u8 *)a5 + 1);
    v41 = *((u8 *)a5 + 2);
    v42 = *((u8 *)a5 + 3);
    ship->m_cmd_a7 = *(u8 *)a5;
    ship->m_1f61 = v40;
    ship->m_1f62 = v41;
    ship->m_1f63 = v42;
    v43 = *((u8 *)a5 + 6);
    v44 = *((u8 *)a5 + 7);
    *(u16 *)&ship->m_1f64 = *((u16 *)a5 + 2);
    ship->m_1f66 = v43;
    ship->m_1f67 = v44;
    v45 = *((u8 *)a5 + 9);
    v46 = *((u8 *)a5 + 10);
    v47 = *((u8 *)a5 + 11);
    ship->m_1f68 = *((u8 *)a5 + 8);
    ship->m_1f69 = v45;
    ship->m_1f6a = v46;
    ship->m_1f6b = v47;
    v48 = *((u8 *)a5 + 14);
    v49 = *((u8 *)a5 + 15);
    ship->m_cmd_a7_dir = *((u16 *)a5 + 6);
    ship->m_1f6e = v48;
    ship->m_1f6f = v49;
    v50 = *((u8 *)a5 + 17);
    v51 = *((u8 *)a5 + 18);
    v52 = *((u8 *)a5 + 19);
    HIBYTE(ship->m_cmd_a7_len) = *((u8 *)a5 + 16);
    BYTE1(ship->m_cmd_a7_len) = v50;
    BYTE2(ship->m_cmd_a7_len) = v51;
    LOBYTE(ship->m_cmd_a7_len) = v52;
    v53 = *((u8 *)a5 + 22);
    v54 = *((u8 *)a5 + 23);
    *(u16 *)&ship->m_1f74 = *((u16 *)a5 + 10);
    ship->m_1f76 = v53;
    ship->m_1f77 = v54;
    v55 = *((u8 *)a5 + 25);
    v56 = *((u8 *)a5 + 26);
    v57 = *((u8 *)a5 + 27);
    ship->m_1f78 = *((u8 *)a5 + 24);
    ship->m_1f79 = v55;
    ship->m_1f7a = v56;
    ship->m_1f7b = v57;
    v58 = *((u8 *)a5 + 30);
    v59 = *((u8 *)a5 + 31);
    ship->m_1f7c = *((u16 *)a5 + 14);
    ship->m_1f7e = v58;
    ship->m_1f7f = v59;
    if ( (ship->m_cmd_a7_dir == 1 || ship->m_cmd_a7_dir == 2) && a7 != 0 && a8 == 0 )
    {
      console_puts("SS2 PIO Address Err cmd:0x");
      v78 = ((void *)((u64)&g_console));
      g_console.set_base(16);
      put_long(ship->m_cmd_a2_08);
      console_puts(" buf:0x");
      g_console.set_base(16);
      (put_number((u64)(a6), 16, 16), 0);
      console_puts(" buflen:");
      put_long(a7);
      console_puts("\n");
      v16 = 33882112;
      goto LABEL_15;
    }
    m_cmd_a7_dir = ship->m_cmd_a7_dir;
    v61 = 12;
    ship->m_nsec = ship->m_cmd_a7_len >> 9;
    ship->m_result_buf = (u64)a5;
    ship->m_done = 0;
    ship->m_ea = (u64)a8;
    if ( m_cmd_a7_dir != 3 )
    {
      v61 = 13;
      if ( m_cmd_a7_dir != 1 )
        v61 = (m_cmd_a7_dir != 2) + 14;
    }
    ship->m_scenario = v61;
    v62 = 1;
    if ( m_cmd_a7_dir != 3 )
    {
      if ( m_cmd_a7_dir == 1 || (v62 = 5, m_cmd_a7_dir == 2) )
        v62 = 4;
    }
    ship->m_stage = v62;
    if ( m_cmd_a7_dir == 3
      && ((v82 = (**(s64 (***)(starship *))(*(u64 *)ship + 224))(ship), ((iosys_device *)v82)->has_ea((u64)(a6)) == 0)
       || ((iosys_device *)v82)->has_ea((u64)(a6 + *((unsigned int *)p_m_cmd_a7 + 4) - 1)) == 0
        ? (v83 = 0)
        : (v83 = ((iosys_device *)v82)->bus_of((u64)(a10), (u64)(a6))),
          ss2_regs_set_dma_size((s64)(((u64)ship->m_regs_obj)), (s64)(a6), (int)(v83)),
          v84 = *((u16 *)p_m_cmd_a7 + 6),
          ship->m_sb_addr = v83,
          v84 == 3) )
    {
      v16 = ss_cmd_issue_ext((ss_cmd *)(((u64)ship->m_cmd_obj)), (s64)(a6), (s64)(p_m_cmd_a7));
    }
    else
    {
      v16 = ss_cmd_issue_ext((ss_cmd *)(((u64)ship->m_cmd_obj)), (s64)(a8), (s64)(p_m_cmd_a7));
    }
    goto LABEL_14;
  }
  if ( a2 < 0xA7 )
  {
    v16 = ss2_hw_reset((s64 *)(((u64)ship->m_proto_obj)));
    if ( v16 != 0 )
      goto LABEL_15;
    goto LABEL_18;
  }
  if ( a2 == 172 )
  {
    if ( a4 <= 3 )
      goto LABEL_7;
    v74 = *(u32 *)a5;
    if ( *(u32 *)a5 == 2 )
    {
      ss2_select_flash((ss2_regs *)(ship->m_regs), 1, -1);
      v92 = nor_flash_identify((nor_dev *)(ship->m_sp_tp), (u32 *)(v94));
      v93 = nor_flash_bus_timing((nor_dev *)(ship->m_sp_tp));
      ss2_select_flash((ss2_regs *)(ship->m_regs), 1, (int)(v93));
      if ( v92 != 0 )
      {
        ss2_select_flash((ss2_regs *)(ship->m_regs), 0, -1);
        v16 = v92;
        goto LABEL_15;
      }
      ship->m_flash_type = 2;
    }
    else if ( v74 == 1 )
    {
      ss2_select_flash((ss2_regs *)(ship->m_regs), 0, -1);
      ship->m_flash_type = 1;
    }
    else
    {
      if ( v74 != 3 )
      {
        v16 = 33882112;
        goto LABEL_15;
      }
      ship->m_flash_type = 3;
      ss2_select_flash((ss2_regs *)(ship->m_regs), 2, -1);
      ss2_enable_ss_interrupt((ss2_regs *)(ship->m_regs));
      v75 = ss2_regs_read_44040((s64)(ship->m_regs));
      v76 = v75 | ((unsigned int)ss2_regs_read_44042((s64)(ship->m_regs)) << 16);
      if ( v76 <= 0x2000000 )
        ((storage_device *)((s64)(ship)))->set_n_blocks((s64)(v76 - 512 - 0x400000LL));
      else
        ((storage_device *)((s64)(ship)))->set_n_blocks(25767424);
    }
LABEL_18:
    v21 = 0;
    starship__on_complete((s64)(ship), ship, 0);
    return v21;
  }
  if ( a2 != 173 )
  {
LABEL_7:
    v16 = 33882112;
LABEL_15:
    v21 = v16;
    starship__on_complete((s64)(ship), ship, (int)(v16));
    return v21;
  }
  console_puts(" TEST: Start.\n");
  v64 = ((u64)&starship__on_test_read);
  v65 = ((u64)ship->m_regs_obj);
  v66 = *(u32 *)(v65 + 128);
  v67 = *(u64 *)(v65 + 120);
  ship->m_tag = a9;
  ship->m_lsn = 512;
  ship->m_nsec = 1;
  ship->m_ea = v67;
  ship->m_done = 0;
  ship->m_retries = 0;
  ship->m_stage = 1;
  ship->m_on_done = v64;
  ship->m_sb_addr = v66;
  ship->m_scenario = 1;
  ss2_regs_set_dma_size((s64)(v65), (s64)(v67), (int)(v66));
  __lwsync();
  v16 = ss_cmd_read_dma((ss_cmd *)(((u64)ship->m_cmd_obj)), (s64)(v67), 512, 1);
LABEL_14:
  v21 = 0;
  if ( v16 != 0 )
    goto LABEL_15;
  return v21;
}

static inline void starship_exec_head(starship *ship, unsigned int cmd, s64 in, unsigned int in_len, u64 in_real, s64 out, unsigned int out_len, u64 out_real, s64 tag, s64 lpar)
{
  ship->m_slots[ship->m_queue_head].m_state = STARSHIP_SLOT_RUNNING;
  ship->m_slots[ship->m_queue_head].m_tag = tag;
  starship__exec_command(ship, cmd, in, in_len, (s64 *)in_real, out, out_len, (u16 *)out_real, tag, lpar);
}

int starship__queue_command(starship *ship, s64 lpar, unsigned int cmd, s64 in, unsigned int in_len, s64 out, unsigned int out_len, s64 tag, int no_queue)
{
  int rc;
  switch ( cmd )
  {
  case 49:
  case 162: case 163: case 164: case 165:
  case 167:
  case 172: case 173:
    break;
  default:
    goto bad;
  }
  u64 in_real = 0;
  u64 out_real = 0;
  if ( in_len != 0 )
  {
    if ( ((storage_device *)ship)->translate_current(in, in_len, &in_real) != 0 )
      goto bad;
  }
  if ( out_len != 0 )
  {
    if ( ((storage_device *)ship)->translate_current(out, out_len, &out_real) != 0 )
      out_real = 0;
  }
  rc = -4;
  if ( check_access(lpar, 2, (s64)((u64)cmd << 32), 1) == 0 )
  {
    if ( ship->m_slots[ship->m_queue_head].m_state == STARSHIP_SLOT_FREE )
    {
      starship_exec_head(ship, cmd, in, in_len, in_real, out, out_len, out_real, tag, lpar);
      rc = 0;
    }
    else
    {
      u32 i = ship->m_queue_head;
      u32 cur;
      for ( int n = 16; ; )
      {
        cur = i++;
        if ( ship->m_slots[cur].m_state == STARSHIP_SLOT_FREE )
          break;
        if ( i > 15 )
          i = 0;
        if ( --n == 0 )
          return -9;
      }
      if ( no_queue != 0 )
        goto bad;
      ship->m_slots[cur].m_state = STARSHIP_SLOT_QUEUED;
      ship->m_slots[cur].m_kind = 2;
      ship->m_slots[cur].m_command.m_cmd = cmd;
      ship->m_slots[cur].m_command.m_in.m_ea = in;
      ship->m_slots[cur].m_command.m_in.m_real = in_real;
      ship->m_slots[cur].m_command.m_in.m_len = in_len;
      ship->m_slots[cur].m_command.m_out.m_ea = out;
      ship->m_slots[cur].m_command.m_out.m_real = out_real;
      ship->m_slots[cur].m_command.m_out.m_len = out_len;
      ship->m_slots[cur].m_tag = tag;
      ship->m_slots[cur].m_lpar = lpar;
      __lwsync();
      rc = 0;
    }
  }
  return rc;
bad:
  return -17;
}

int starship__start_command(starship *ship, s64 a2, unsigned int a3, s64 a4, unsigned int a5, s64 a6, unsigned int a7, u64 *tag)
{
  u64 t = *tag;

  if ( t_hv_thread.m_thread->m_thread == (int)ship->m_lock_owner && ship->m_lock_held != 0 )
    return starship__queue_command(ship, a2, a3, a4, a5, a6, a7, t, 0);
  spin_lock::guard g((spin_lock *)&ship->m_intr_lock);
  return starship__queue_command(ship, a2, a3, a4, a5, a6, a7, t, 0);
}

s64 starship__v43(starship *ship)
{
  u64 _R0;
  u64 _R9;
  u64 _R27;
  volatile u32 *_R30;
  unsigned int m_regs_ok;
  s64 result;
  s64 v5;
  u64 v6;
  u64 v7;
  s64 v8;
  s64 v9;
  s64 v10;
  s64 v11;
  s64 v12;
  u64 *v13;
  u64 v14;
  u64 v15;
  u64 m_self;
  char v22;
  u64 m_cmd_obj;
  u64 m_encdec_dev;
  s64 *m_proto_obj;
  int v26;
  u64 m_regs_obj;
  u64 v29;
  unsigned int v30;
  u64 v32;
  ss_cmd *v33;
  u16 v34;
  unsigned int v35;
  u64 v36;
  u64 v37;
  u64 m_sp_tp_obj;
  u64 v40[3];

  m_regs_ok = ship->m_regs_ok;
  result = -2;
  if ( m_regs_ok != 0 )
  {
    v5 = ((u64)(&std::nothrow));
    v6 = (s64)operator new((unsigned long)(96), std::nothrow);
    if ( v6 != 0 )
    {
      *(u64 *)v6 = ((u64)ship->m_regs_obj);
      *(u8 *)(v6 + 88) = 0;
      ship->m_proto_obj = (s64 *)(v6);
      v13 = (u64 *)(s64)operator new((unsigned long)(56), std::nothrow);
      if ( v13 != 0 )
      {
        m_self = ship->m_self;
        *v13 = ((u64)ship->m_proto_obj);
        ship->m_cmd_obj = (ss_cmd *)((u64)v13);
        _R30 = (u32 *)(m_self + 8488);
        _R0 = (__typeof__(_R0))__mfmsr();
        _R27 = _R0;
        while ( 1 )
        {
          _R0 = 1;
          __mtmsrd((u64)_R0);
          _R9 = (__typeof__(_R9))__swap32(_R30, _R0);
          if ( (u32)_R9 == 0 )
            break;
          __mtmsrd((u64)_R27);
          while ( *_R30 != 0 )
            ;
        }
        m_cmd_obj = ((u64)ship->m_cmd_obj);
        m_encdec_dev = ship->m_encdec_dev;
        m_proto_obj = (s64 *)((u64)ship->m_proto_obj);
        ship->m_proto = (u64)m_proto_obj;
        ship->m_cmd = m_cmd_obj;
        ship->m_encdec = m_encdec_dev;
        ship->m_cmd_regs = m_cmd_obj + 8;
        ship->m_cmd_result = m_cmd_obj + 48;
        if ( ship->m_flash_type == 2 )
        {
          m_sp_tp_obj = ((u64)ship->m_sp_tp_obj);
          ship->m_on_done = 0;
          nor_flash_get_size((nor_dev *)(m_sp_tp_obj), (u64 *)(v40));
          nor_flash_chip_count((nor_dev *)(((u64)ship->m_sp_tp_obj)));
          ((storage_device *)((s64)(ship)))->set_n_blocks((s64)(v40[0] >> 9));
          ((storage_device *)((s64)(ship)))->set_blk_size(512);
          ship->m_tag = 0;
          starship__on_complete((s64)(ship->m_self), ship, 0);
          result = 0;
        }
        else if ( ship->m_flash_type == 3 )
        {
          v34 = ss2_regs_read_44040((s64)(ship->m_regs));
          v35 = v34 | ((unsigned int)ss2_regs_read_44042((s64)(ship->m_regs)) << 16);
          if ( v35 <= 0x2000000 )
            ((storage_device *)((s64)(ship)))->set_n_blocks((s64)(v35 - 512 - 0x400000LL));
          else
            ((storage_device *)((s64)(ship)))->set_n_blocks(25767424);
          ((storage_device *)((s64)(ship)))->set_blk_size(512);
          ship->m_option_info0 = 0;
          ship->m_option_info1 = 0;
          v36 = ship->m_self;
          ship->m_bad_blocks_default = 0;
          ship->m_bad_blocks_after_format = 0;
          ship->m_fw_revision = 0;
          ship->m_tag = 0;
          v37 = ship->m_self;
          *(u32 *)(v36 + 5640) = 1;
          starship__on_complete((s64)(v37), ship, 0);
          result = 0;
        }
        else
        {
          v26 = ss2_hw_reset((s64 *)(m_proto_obj));
          if ( v26 != 0 )
          {
            ss2_regs_puts((s64)(((u64)ship->m_regs_obj)), "Starship Reset Error:");
            ss2_print_number((s64)(((u64)ship->m_regs_obj)), (u64)(v26), (unsigned int)(8u), (unsigned int)(0x10u));
            ss2_regs_puts((s64)(((u64)ship->m_regs_obj)), "\n");
          }
          m_regs_obj = ((u64)ship->m_regs_obj);
          v29 = *(u64 *)(m_regs_obj + 120);
          v30 = *(u32 *)(m_regs_obj + 128);
          ss2_regs_set_dma_size((s64)(m_regs_obj), (s64)(v29), (int)(v30));
          v32 = ((u64)&starship__on_identify);
          v33 = (ss_cmd *)((u64)ship->m_cmd_obj);
          ship->m_tag = 0;
          ship->m_nsec = 1;
          ship->m_done = 0;
          ship->m_ea = v29;
          ship->m_sb_addr = v30;
          ship->m_stage = 4;
          ship->m_on_done = v32;
          ship->m_scenario = 2;
          result = (int)ss_cmd_identify((ss_cmd *)(v33), (s64)(v29));
        }
        __lwsync();
        *_R30 = 0;
        __mtmsrd((u64)_R27);
      }
      else
      {
        v14 = ((u64)ship->m_proto_obj);
        ship->m_cmd_obj = 0;
        if ( v14 != 0 )
          (operator delete((void *)(v14)), 0);
        v15 = ((u64)ship->m_regs_obj);
        ship->m_proto_obj = 0;
        if ( v15 != 0 )
          (**(void (***)(void))(*(u64 *)v15 + 8LL))();
        ship->m_regs_obj = 0;
        return -2;
      }
    }
    else
    {
      v7 = ((u64)ship->m_regs_obj);
      ship->m_proto_obj = 0;
      if ( v7 != 0 )
        (**(void (***)(void))(*(u64 *)v7 + 8LL))();
      ship->m_regs_obj = 0;
      return -2;
    }
  }
  return result;
}

typedef u8 (*result_hook)(s64);
typedef u8 (*done_hook)();

static inline void emmc_request_failed(volatile starship_state *st, starship *ship, s64 result, int status)
{
  if ( (result_hook)st->m_on_done != 0 )
  {
    st->m_error = status;
    if ( ((result_hook)st->m_on_done)(result) == 0 )
      return;
  }
  starship__on_complete(st->m_self, ship, status);
}

void starship__intr_emmc_ext_write(s64 result, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_error != 0 )
    goto error;
  if ( st->m_stage == 17 || st->m_stage == 1 || st->m_stage == 18 )
  {
    u16 err = st->m_emmc_resp0 & 0x2000 | st->m_emmc_resp1 & 0xE0D8U;
    u32 state = st->m_emmc_resp0 >> 9 & 0xF;
    if ( err != 0 )
    {
      st->m_stage = 6;
      if ( state == 6 )
        ss_cmd_840c((ss_cmd *)st->m_cmd);
      else
        ss_cmd_840d((ss_cmd *)st->m_cmd);
      return;
    }
  }
  if ( st->m_stage == 17 )
  {
    st->m_stage = 1;
    ss_cmd_8d19((ss_cmd *)st->m_cmd, st->m_unused_20  , st->m_lsn, (u16)st->m_nsec);
  }
  else if ( st->m_stage == 1 )
  {
    ((ss_taskfile *)st->m_cmd_regs)->m_size = st->m_chunk << 9;
    if ( st->m_nsec <= st->m_done + st->m_chunk )
    {
      st->m_more = 0;
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
    }
    else
    {
      st->m_more = 1;
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 1);
    }
    st->m_stage = 2;
  }
  else if ( st->m_stage == 2 )
  {
    st->m_done += st->m_chunk;
    if ( st->m_nsec <= st->m_done )
    {
      st->m_stage = 18;
      ss_cmd_840d((ss_cmd *)st->m_cmd);
      return;
    }
    u32 n = st->m_nsec - st->m_done;
    if ( n > 32 )
      n = 32;
    st->m_chunk = n;
    ss2_regs_set_dma_size(st->m_regs, st->m_ea + (st->m_done << 9), st->m_sb_addr + (st->m_done << 9));
    st->m_stage = 2;
    ((ss_taskfile *)st->m_cmd_regs)->m_size = st->m_chunk << 9;
    if ( st->m_nsec <= st->m_done + st->m_chunk )
    {
      st->m_more = 0;
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
    }
    else
    {
      st->m_more = 1;
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 1);
    }
  }
  else if ( st->m_stage == 18 )
  {
    if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
      starship__on_complete(st->m_self, ship, 0);
  }
  else if ( st->m_stage == 6 )
  {
    if ( (int)st->m_retries <= 2 )
    {
      st->m_retries++;
      st->m_more = 0;
      st->m_done = 0;
      st->m_error = 0;
      u32 n = 32;
      if ( st->m_nsec <= 32 )
        n = st->m_nsec;
      st->m_chunk = n;
      ss2_regs_set_dma_size(st->m_regs, st->m_ea, st->m_sb_addr);
      st->m_stage = 17;
      ss_cmd_8417_count((ss_cmd *)st->m_cmd, st->m_nsec, 1);
      return;
    }
    emmc_request_failed(st, ship, result, 0x2030C00);
  }
  return;

error:
  if ( st->m_stage != 6 )
  {
    st->m_stage = 6;
    ss_cmd_840c((ss_cmd *)st->m_cmd);
    return;
  }
  emmc_request_failed(st, ship, result, 0x2030C00);
}

static inline void emmc_rw_failed(volatile starship_state *st, starship *ship)
{
  if ( (done_hook)st->m_on_done != 0 )
  {
    st->m_error = 0x2031100;
    if ( ((done_hook)st->m_on_done)() == 0 )
      return;
  }
  starship__on_complete(st->m_self, ship, 0x2031100);
}

void starship__intr_emmc_rw(s64 result, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_error == 0 )
  {
    if ( st->m_stage == 1 )
    {
      ((ss_taskfile *)st->m_cmd_regs)->m_size = st->m_chunk << 9;
      if ( st->m_nsec <= st->m_done + st->m_chunk )
      {
        st->m_more = 0;
        ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
      }
      else
      {
        st->m_more = 1;
        ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 1);
      }
      st->m_stage = 2;
    }
    else if ( st->m_stage == 2 )
    {
      st->m_done += st->m_chunk;
      if ( st->m_nsec <= st->m_done )
      {
        if ( st->m_scenario == 22 )
        {
          st->m_stage = 3;
          ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
          return;
        }
        goto done;
      }
      u32 n = st->m_nsec - st->m_done;
      if ( n > 32 )
        n = 32;
      st->m_chunk = n;
      ss2_regs_set_dma_size(st->m_regs, st->m_ea + (st->m_done << 9), st->m_sb_addr + (st->m_done << 9));
      st->m_stage = 2;
      ((ss_taskfile *)st->m_cmd_regs)->m_size = st->m_chunk << 9;
      if ( st->m_nsec <= st->m_done + st->m_chunk )
      {
        st->m_more = 0;
        ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
      }
      else
      {
        st->m_more = 1;
        ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 1);
      }
    }
    else if ( st->m_stage == 3 )
    {
    done:
      if ( (done_hook)st->m_on_done == 0 || ((done_hook)st->m_on_done)() != 0 )
        starship__on_complete(st->m_self, ship, 0);
    }
    else if ( st->m_stage == 6 )
    {
      if ( (int)st->m_retries <= 2 )
      {
        st->m_retries++;
        st->m_more = 0;
        st->m_done = 0;
        st->m_error = 0;
        u32 n = 32;
        if ( st->m_nsec <= 32 )
          n = st->m_nsec;
        st->m_chunk = n;
        ss2_regs_set_dma_size(st->m_regs, st->m_ea, st->m_sb_addr);
        st->m_stage = 1;
        ss_cmd_read_dma((ss_cmd *)st->m_cmd, st->m_ea, st->m_lsn, (u16)st->m_nsec);
        return;
      }
      emmc_rw_failed(st, ship);
    }
    return;
  }
  if ( st->m_scenario == 23 )
  {
    if ( (int)st->m_retries <= 2 )
    {
      st->m_retries++;
      st->m_more = 0;
      st->m_done = 0;
      st->m_error = 0;
      u32 n = 32;
      if ( st->m_nsec <= 32 )
        n = st->m_nsec;
      st->m_chunk = n;
      ss2_regs_set_dma_size(st->m_regs, st->m_ea, st->m_sb_addr);
      st->m_stage = 1;
      ss_cmd_write_dma((ss_cmd *)st->m_cmd, st->m_ea, st->m_lsn, (u16)st->m_nsec);
      return;
    }
    if ( (done_hook)st->m_on_done == 0 || ((done_hook)st->m_on_done)() != 0 )
      starship__on_complete(st->m_self, ship, 0x2030C00);
    return;
  }
  if ( st->m_stage == 6 )
  {
    emmc_rw_failed(st, ship);
    return;
  }
  st->m_stage = 6;
  ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
}

static inline void arm_edec_timer(volatile starship_state *st)
{
  (void)st->m_self;
  if ( st->m_edec_timer_armed != 0 )
    return;
  st->m_timer_list = (u64)patac_cpu_timers();
  u64 *timer = (u64 *)st->m_timer;
  u64 tb = starship_tb();
  u64 ticks = st->m_tb_per_usec * 2000;
  void *list = (void *)st->m_timer_list;
  void *t = (void *)st->m_timer;
  *timer = tb + ticks;
  timer_list_add(list, t);
  st->m_edec_timer_armed = 1;
}

static inline void edec_read_failed(volatile starship_state *st, starship *ship, s64 result)
{
  if ( (result_hook)st->m_on_done != 0 && ((result_hook)st->m_on_done)(result) == 0 )
    return;
  starship__on_complete(st->m_self, ship, 0x2031100);
}

void starship__intr_emmc_edec_read(s64 result, starship *ship, int edec)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_error == 0 && edec == 0 && st->m_stage == 1 )
  {
    if ( st->m_nsec <= st->m_done + st->m_chunk )
      st->m_more = 0;
    else
      st->m_more = 1;
    st->m_stage = 2;
    ((ss_taskfile *)st->m_cmd_regs)->m_size = st->m_chunk << 9;
    ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
    return;
  }
  if ( st->m_edec_kind == 1 )
  {
    st->m_edec_pending = 1;
    return;
  }
  if ( st->m_edec_kind == 2 )
  {
    st->m_edec_kind = 1;
    int rc = ((encdec_device *)st->m_encdec)->queue_storage((encdec_request *)&st->m_edec_usr_addr);
    if ( rc == 0 )
    {
      arm_edec_timer(st);
      return;
    }
    if ( rc == -10 )
    {
      st->m_edec_kind = 2;
      arm_edec_timer(st);
      return;
    }
    st->m_edec_kind = 0;
    st->m_edec_result = rc;
  }
  if ( st->m_error != 0 || st->m_edec_result != 0 )
  {
    st->m_more = 0;
    if ( st->m_stage != 6 )
    {
      st->m_stage = 6;
      ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
      return;
    }
    edec_read_failed(st, ship, result);
    return;
  }
  if ( st->m_stage == 2 )
  {
    st->m_edec_lbn = st->m_lsn + st->m_done;
    st->m_edec_num = st->m_chunk;
    st->m_edec_usr_addr = st->m_unused_20 + (st->m_done << 9);
    st->m_edec_usr_offset = 0;
    st->m_edec_dsc_addr = st->m_unused_20 + (st->m_done << 9);
    st->m_edec_dsc_offset = 0;
    st->m_done += st->m_chunk;
    if ( st->m_nsec <= st->m_done )
    {
      st->m_stage = 3;
      st->m_more = 0;
      ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
    }
    else
    {
      u32 n = st->m_nsec - st->m_done;
      if ( n > 4 )
        n = 4;
      st->m_chunk = n;
      ss2_regs_set_dma_size(st->m_regs, st->m_ea + (st->m_done << 9), st->m_sb_addr + (st->m_done << 9));
      ((ss_taskfile *)st->m_cmd_regs)->m_size = st->m_chunk << 9;
      st->m_stage = 2;
      if ( st->m_nsec <= st->m_done + st->m_chunk )
        st->m_more = 0;
      else
        st->m_more = 1;
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
    }
    st->m_edec_secsize = 512;
    st->m_edec_result = 0;
    st->m_edec_ss_io_count = 0;
    st->m_edec_xts = st->m_1668;
    st->m_edec_kind = 1;
    st->m_edec_done = (u64)&starship__on_edec_done;
    st->m_edec_done_arg = (u64)ship;
    if ( ((encdec_device *)st->m_encdec)->queue_storage((encdec_request *)&st->m_edec_usr_addr) != 0 )
      st->m_edec_kind = 2;
  }
  else if ( st->m_stage == 3 )
  {
    if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
      starship__on_complete(st->m_self, ship, 0);
  }
  else if ( st->m_stage == 6 )
  {
    if ( (int)st->m_retries <= 2 )
    {
      st->m_retries++;
      st->m_ea = st->m_unused_20;
      st->m_done = 0;
      st->m_stage = 1;
      u32 n = 4;
      if ( st->m_nsec <= 4 )
        n = st->m_nsec;
      st->m_chunk = n;
      st->m_edec_lbn = st->m_lsn;
      st->m_edec_num = st->m_chunk;
      st->m_edec_usr_addr = st->m_unused_20;
      st->m_edec_usr_offset = 0;
      st->m_edec_usr_addr = st->m_unused_20;
      st->m_edec_dsc_offset = 0;
      ss2_regs_set_dma_size(st->m_regs, st->m_ea, st->m_sb_addr);
      ss_cmd_read_dma((ss_cmd *)st->m_cmd, st->m_ea, st->m_lsn, (u16)st->m_nsec);
      return;
    }
    edec_read_failed(st, ship, result);
  }
}

s64 starship__intr_emmc_edec_ext_write(s64 result, starship *ship, int a3)
{
  u64 _R3;
  u64 _R9;
  char *state;
  u64 m_regs;
  s64 v8;
  int v9;
  s64 v10;
  int v11;
  int v12;
  s64 v14;
  u64 *v16;
  s64 *v17;
  u64 m_emmc_resp0;
  s64 *m_proto;
  int v20;
  u64 m_cmd_regs;
  s64 v22;
  starship *v23;
  int v24;
  s64 v26;
  u64 *v28;
  u64 *v29;
  s64 *v30;
  u64 v31;
  s64 v32;
  s64 v33;
  u32 *v34;
  s64 v36;
  char v37;
  unsigned int v39;
  s64 v40;
  s64 v41;
  s64 v43;
  s64 v44;
  ss_cmd *v45;
  int v46;
  s64 v47;
  s64 *v48;
  s64 v49;
  s64 *v50;
  u32 v51[2];
  u64 v52[3];

  state = ship->m_state;
  m_regs = ship->m_regs;
  v8 = result;
  v9 = *(u32 *)(m_regs + 128);
  v10 = *(u64 *)(m_regs + 120);
  if ( ship->m_stage == 1 && a3 == 0 )
  {
    m_emmc_resp0 = ship->m_emmc_resp0;
    if ( ship->m_error == 0 && (ship->m_emmc_resp0 & 0x2000 | ship->m_emmc_resp1 & 0xE0D8) == 0 )
    {
      ship->m_stage = 2;
      if ( ship->m_nsec > ship->m_done )
      {
        ship->m_more = 1;
        m_proto = (s64 *)ship->m_proto;
        v20 = 1;
      }
      else
      {
        ship->m_more = 0;
        m_proto = (s64 *)ship->m_proto;
        v20 = 0;
      }
      m_cmd_regs = ship->m_cmd_regs;
      return ss_transfer((s64 *)(m_proto), (s64)(m_cmd_regs), (int)(v20));
    }
    ship->m_stage = 6;
    if ( ((m_emmc_resp0 >> 9) & 0xF) != 6 )
      goto LABEL_38;
LABEL_7:
    return ss_cmd_840c((ss_cmd *)(*((u64 *)state + 40)));
  }
  if ( ship->m_edec_kind == 1 )
  {
    ship->m_edec_pending = 1;
    return result;
  }
  if ( ship->m_edec_kind == 2 )
  {
    ship->m_edec_kind = 1;
    result = (s64)((encdec_device *)(ship->m_encdec))->queue_storage((encdec_request *)(&ship->m_edec_usr_addr));
    if ( (u32)result != 0 )
    {
      if ( (u32)result != -10 )
      {
        *((u32 *)state + 65) = 0;
        *((u32 *)state + 64) = result;
        goto LABEL_4;
      }
      *((u32 *)state + 65) = 2;
      if ( state[2362] != 0 )
        return result;
      _R3 = (__typeof__(_R3))__mfpir();
      v36 = (s64)sub_2BF304((long)((unsigned int)_R3));
      _R9 = *(u64 *)v36;
      *((u64 *)state + 44) = *(u64 *)(*(u64 *)v36 + 40LL) + 0x480;
      v28 = *((u64 **)state + 43);
      do
        _R9 = (__typeof__(_R9))__mftb();
      while ( (u32)_R9 == 0 );
    }
    else
    {
      if ( state[2362] != 0 )
        return result;
      _R3 = (__typeof__(_R3))__mfpir();
      v26 = (s64)sub_2BF304((long)((unsigned int)_R3));
      _R9 = *(u64 *)v26;
      *((u64 *)state + 44) = *(u64 *)(*(u64 *)v26 + 40LL) + 0x480;
      v28 = *((u64 **)state + 43);
      do
        _R9 = (__typeof__(_R9))__mftb();
      while ( (u32)_R9 == 0 );
    }
LABEL_43:
    v29 = *((u64 **)state + 44);
    v30 = *((s64 **)state + 43);
    *v28 = _R9 + 2000LL * *((u64 *)state + 15);
    result = (timer_list_add((void *)(v29), (void *)(v30)), 0);
    state[2362] = 1;
    return result;
  }
LABEL_4:
  if ( *((u32 *)state + 17) != 0 || *((u32 *)state + 64) != 0 )
  {
    if ( *((u32 *)state + 20) != 6 )
    {
      *((u32 *)state + 20) = 6;
      goto LABEL_7;
    }
LABEL_33:
    if ( *((u64 *)state + 12) != 0 )
    {
      result = (**((u8 (***)(s64))state + 12))(v8);
      if ( (u32)result == 0 )
        return result;
    }
    v22 = *((u64 *)state + 41);
    v23 = ship;
    v24 = 33754112;
    return starship__on_complete((s64)(v22), (starship *)(v23), (int)(v24));
  }
  if ( *((u32 *)state + 20) == 17 || *((u32 *)state + 20) == 18 )
  {
    v31 = *((u16 *)state + 1208);
    if ( (*((u16 *)state + 1208) & 0x2000 | *((u16 *)state + 1209) & 0xE0D8) != 0 )
    {
      *((u32 *)state + 20) = 6;
      if ( ((v31 >> 9) & 0xF) == 6 )
        goto LABEL_7;
LABEL_38:
      return ss_cmd_840d((ss_cmd *)(*((u64 *)state + 40)));
    }
  }
  if ( *((u32 *)state + 20) == 7 )
  {
    *((u32 *)state + 20) = 17;
    return ss_cmd_8417((ss_cmd *)(*((ss_cmd **)state + 40)), (s16)(*((u32 *)state + 6)), 1);
  }
  if ( *((u32 *)state + 20) == 18 )
  {
    if ( *((u64 *)state + 12) != 0 )
    {
      result = (**((u8 (***)(s64))state + 12))(v8);
      if ( (u32)result == 0 )
        return result;
    }
    v22 = *((u64 *)state + 41);
    v23 = ship;
    v24 = 0;
    return starship__on_complete((s64)(v22), (starship *)(v23), (int)(v24));
  }
  v11 = *((u32 *)state + 20);
  v52[0] = v10;
  v52[1] = v10 + 2048;
  if ( v11 != 17 && *((u32 *)state + 20) != 2 )
  {
    if ( *((u32 *)state + 20) != 6 )
      return result;
    if ( *((int *)state + 18) <= 2 )
    {
      ++*((u32 *)state + 18);
      *((u32 *)state + 17) = 0;
      state[2436] = 0;
      *((u32 *)state + 15) = 0;
      *((u32 *)state + 20) = 7;
      v12 = 4;
      if ( *((u32 *)state + 6) <= 4u )
        v12 = *((u32 *)state + 6);
      *((u32 *)state + 16) = v12;
      *((u32 *)state + 64) = 0;
      *((u32 *)state + 21) = 0;
      *((u64 *)state + 27) = *((u64 *)state + 2);
      *((u32 *)state + 56) = *((u32 *)state + 16);
      *((u64 *)state + 21) = *((u64 *)state + 4);
      *((u32 *)state + 44) = 0;
      *((u64 *)state + 24) = v52[*((int *)state + 21)];
      *((u32 *)state + 50) = 0;
      *((u32 *)state + 65) = 0;
      state[2437] = 1;
      result = (s64)((encdec_device *)(*((u64 *)state + 42)))->queue_storage((encdec_request *)((state + 168)));
      if ( (u32)result != 0 )
      {
        *((u32 *)state + 65) = 2;
        if ( *(u8 *)(v8 + 8010) == 0 )
        {
          _R3 = (__typeof__(_R3))__mfpir();
          v14 = (s64)sub_2BF304((long)((unsigned int)_R3));
          _R9 = *(u64 *)v14;
          *(u64 *)(v8 + 6000) = *(u64 *)(*(u64 *)v14 + 40LL) + 0x480;
          do
            _R9 = (__typeof__(_R9))__mftb();
          while ( (u32)_R9 == 0 );
          v16 = *(u64 **)(v8 + 6000);
          v17 = *(s64 **)(v8 + 5992);
          *v17 = _R9 + 2000LL * *(u64 *)(v8 + 5768);
          result = (timer_list_add((void *)(v16), (void *)(v17)), 0);
          *(u8 *)(v8 + 8010) = 1;
        }
      }
      return result;
    }
    goto LABEL_33;
  }
  if ( *((u32 *)state + 6) <= *((u32 *)state + 15) )
  {
    *((u32 *)state + 20) = 18;
    goto LABEL_38;
  }
  v32 = *((u64 *)state + 37);
  v33 = *((int *)state + 21);
  v34 = &v51[2 * *((int *)state + 21)];
  v51[0] = v9;
  v51[1] = v9 + 2048;
  ss2_regs_set_dma_size((s64)(v32), (s64)(*((u64 *)v34 + 1)), (int)(v51[v33]));
  if ( *((u32 *)state + 15) != 0 )
  {
    *(u32 *)(*((u64 *)state + 19) + 24LL) = *((u32 *)state + 16) << 9;
    *((u32 *)state + 20) = 2;
    *((u32 *)state + 15) += *((u32 *)state + 16);
    if ( *((u32 *)state + 6) <= *((u32 *)state + 15) )
    {
      v20 = 0;
      state[2436] = 0;
      m_proto = *((s64 **)state + 38);
      m_cmd_regs = *((u64 *)state + 19);
      return ss_transfer((s64 *)(m_proto), (s64)(m_cmd_regs), (int)(v20));
    }
    state[2436] = 1;
    v37 = 0;
    ss_transfer((s64 *)(*((s64 **)state + 38)), (s64)(*((u64 *)state + 19)), 1);
  }
  else
  {
    v37 = 1;
    *((u32 *)state + 20) = 1;
    *(u64 *)(v8 + 8496) = *(u64 *)&v51[2 * *((int *)state + 21) + 2];
    v44 = *((u64 *)state + 2);
    v45 = *((ss_cmd **)state + 40);
    *(u32 *)(v8 + 8512) = *((u32 *)state + 6);
    v46 = *((u32 *)state + 21);
    *(u64 *)(v8 + 8504) = v44;
    result = ss_cmd_8d19((ss_cmd *)(v45), (s64)(*(u64 *)&v51[2 * v46 + 2]), (int)(*((u64 *)state + 2)), (int)((u16)*((u32 *)state + 6)));
    *((u32 *)state + 15) += *((u32 *)state + 16);
    *(u32 *)(*((u64 *)state + 19) + 24LL) = *((u32 *)state + 16) << 9;
    if ( *((u32 *)state + 6) <= *((u32 *)state + 15) )
      return result;
  }
  v39 = *((u32 *)state + 6) - *((u32 *)state + 15);
  if ( v39 > 4 )
    v39 = 4;
  *((u32 *)state + 16) = v39;
  v40 = ((u64)&starship__on_edec_done);
  *((u32 *)state + 21) ^= 1u;
  *((u64 *)state + 27) = *((u64 *)state + 2) + *((unsigned int *)state + 15);
  *((u32 *)state + 56) = *((u32 *)state + 16);
  v41 = *((unsigned int *)state + 15);
  LODWORD(v41) = (u32)v41 << 9;
  *((u64 *)state + 21) = *((u64 *)state + 4) + v41;
  *((u32 *)state + 44) = 0;
  *((u64 *)state + 24) = *(u64 *)&v51[2 * *((int *)state + 21) + 2];
  *((u32 *)state + 50) = 0;
  *((u32 *)state + 57) = 512;
  *((u32 *)state + 64) = 0;
  *((u32 *)state + 66) = 0;
  *((u32 *)state + 72) = *((u32 *)state + 22);
  *((u32 *)state + 65) = 1;
  *((u64 *)state + 30) = v40;
  *((u64 *)state + 31) = ship;
  result = (s64)((encdec_device *)(*((u64 *)state + 42)))->queue_storage((encdec_request *)((state + 168)));
  if ( (u32)result != 0 )
  {
    *((u32 *)state + 65) = 2;
    if ( v37 == 0 && state[2362] == 0 )
    {
      _R3 = (__typeof__(_R3))__mfpir();
      v43 = (s64)sub_2BF304((long)((unsigned int)_R3));
      _R9 = *(u64 *)v43;
      *((u64 *)state + 44) = *(u64 *)(*(u64 *)v43 + 40LL) + 0x480;
      v28 = *((u64 **)state + 43);
      do
        _R9 = (__typeof__(_R9))__mftb();
      while ( (u32)_R9 == 0 );
      goto LABEL_43;
    }
  }
  return result;
}

s64 starship__intr_emmc_edec_write(s64 result, starship *ship, int a3)
{
  u64 _R3;
  u64 _R9;
  char *state;
  u64 m_regs;
  s64 v9;
  int v10;
  s64 v11;
  int v12;
  u8 (**m_on_done)(s64);
  s64 v14;
  starship *v15;
  int v16;
  s64 *m_proto;
  int v18;
  u64 m_cmd_regs;
  int v20;
  s64 v22;
  u64 *v24;
  s64 *v25;
  s64 v27;
  u64 *v29;
  u64 *v30;
  s64 *v31;
  s64 v32;
  s64 v33;
  u32 *v34;
  unsigned int v35;
  s64 v36;
  s64 v37;
  s64 v39;
  char v40;
  unsigned int v42;
  s64 v43;
  s64 v44;
  s64 v46;
  s64 v47;
  ss_cmd *v48;
  int v49;
  u32 v50[2];
  u64 v51[3];

  state = ship->m_state;
  m_regs = ship->m_regs;
  v9 = result;
  v10 = *(u32 *)(m_regs + 128);
  v11 = *(u64 *)(m_regs + 120);
  if ( ship->m_stage == 1 && a3 == 0 )
  {
    if ( ship->m_error == 0 )
    {
      ship->m_stage = 2;
      if ( ship->m_nsec > ship->m_done )
      {
        ship->m_more = 1;
        m_proto = (s64 *)ship->m_proto;
        v18 = 1;
      }
      else
      {
        ship->m_more = 0;
        m_proto = (s64 *)ship->m_proto;
        v18 = 0;
      }
      m_cmd_regs = ship->m_cmd_regs;
      return ss_transfer((s64 *)(m_proto), (s64)(m_cmd_regs), (int)(v18));
    }
    if ( (int)ship->m_retries <= 2 )
    {
      v35 = ship->m_retries + 1;
      v36 = *(u64 *)(result + 8496);
      v37 = *(u64 *)(result + 8504);
      *((u32 *)state + 18) = v35;
      *((u32 *)state + 20) = 1;
      return ss_cmd_write_dma((ss_cmd *)(*((ss_cmd **)state + 40)), (s64)(v36), (int)(v37), (int)(*(u16 *)(result + 8514)));
    }
    if ( ship->m_on_done == 0 )
      goto LABEL_10;
    m_on_done = (u8 (**)(s64))ship->m_on_done;
LABEL_9:
    result = (*m_on_done)(result);
    if ( (u32)result != 0 )
      goto LABEL_10;
    return result;
  }
  if ( ship->m_edec_kind == 1 )
  {
    ship->m_edec_pending = 1;
    return result;
  }
  if ( ship->m_edec_kind == 2 )
  {
    ship->m_edec_kind = 1;
    result = (s64)((encdec_device *)(ship->m_encdec))->queue_storage((encdec_request *)(&ship->m_edec_usr_addr));
    if ( (u32)result != 0 )
    {
      if ( (u32)result != -10 )
      {
        *((u32 *)state + 65) = 0;
        *((u32 *)state + 64) = result;
        goto LABEL_4;
      }
      *((u32 *)state + 65) = 2;
      if ( state[2362] != 0 )
        return result;
      _R3 = (__typeof__(_R3))__mfpir();
      v39 = (s64)sub_2BF304((long)((unsigned int)_R3));
      _R9 = *(u64 *)v39;
      *((u64 *)state + 44) = *(u64 *)(*(u64 *)v39 + 40LL) + 0x480;
      v29 = *((u64 **)state + 43);
      do
        _R9 = (__typeof__(_R9))__mftb();
      while ( (u32)_R9 == 0 );
    }
    else
    {
      if ( state[2362] != 0 )
        return result;
      _R3 = (__typeof__(_R3))__mfpir();
      v27 = (s64)sub_2BF304((long)((unsigned int)_R3));
      _R9 = *(u64 *)v27;
      *((u64 *)state + 44) = *(u64 *)(*(u64 *)v27 + 40LL) + 0x480;
      v29 = *((u64 **)state + 43);
      do
        _R9 = (__typeof__(_R9))__mftb();
      while ( (u32)_R9 == 0 );
    }
LABEL_39:
    v30 = *((u64 **)state + 44);
    v31 = *((s64 **)state + 43);
    *v29 = _R9 + 2000LL * *((u64 *)state + 15);
    result = (timer_list_add((void *)(v30), (void *)(v31)), 0);
    state[2362] = 1;
    return result;
  }
LABEL_4:
  v12 = *((u32 *)state + 17);
  v51[0] = v11;
  v51[1] = v11 + 2048;
  if ( v12 != 0 || *((u32 *)state + 64) != 0 )
  {
    if ( *((u32 *)state + 17) == 0 && *((u32 *)state + 20) == 2 && *((int *)state + 18) <= 2 )
    {
      ++*((u32 *)state + 18);
      *((u32 *)state + 17) = 0;
      state[2436] = 0;
      *((u32 *)state + 15) = 0;
      *((u32 *)state + 20) = 7;
      v20 = 4;
      if ( *((u32 *)state + 6) <= 4u )
        v20 = *((u32 *)state + 6);
      *((u32 *)state + 16) = v20;
      *((u32 *)state + 64) = 0;
      *((u32 *)state + 21) = 0;
      *((u64 *)state + 27) = *((u64 *)state + 2);
      *((u32 *)state + 56) = *((u32 *)state + 16);
      *((u64 *)state + 21) = *((u64 *)state + 4);
      *((u32 *)state + 44) = 0;
      *((u64 *)state + 24) = v51[*((int *)state + 21)];
      *((u32 *)state + 50) = 0;
      *((u32 *)state + 65) = 0;
      state[2437] = 1;
      result = (s64)((encdec_device *)(*((u64 *)state + 42)))->queue_storage((encdec_request *)((state + 168)));
      if ( (u32)result != 0 )
      {
        *((u32 *)state + 65) = 2;
        if ( *(u8 *)(v9 + 8010) == 0 )
        {
          _R3 = (__typeof__(_R3))__mfpir();
          v22 = (s64)sub_2BF304((long)((unsigned int)_R3));
          _R9 = *(u64 *)v22;
          *(u64 *)(v9 + 6000) = *(u64 *)(*(u64 *)v22 + 40LL) + 0x480;
          do
            _R9 = (__typeof__(_R9))__mftb();
          while ( (u32)_R9 == 0 );
          v24 = *(u64 **)(v9 + 6000);
          v25 = *(s64 **)(v9 + 5992);
          *v25 = _R9 + 2000LL * *(u64 *)(v9 + 5768);
          result = (timer_list_add((void *)(v24), (void *)(v25)), 0);
          *(u8 *)(v9 + 8010) = 1;
        }
      }
      return result;
    }
    if ( *((u64 *)state + 12) == 0 )
    {
LABEL_10:
      v14 = *((u64 *)state + 41);
      v15 = ship;
      v16 = 33754112;
      return starship__on_complete((s64)(v14), (starship *)(v15), (int)(v16));
    }
    m_on_done = *((u8 (***)(s64))state + 12);
    result = v9;
    goto LABEL_9;
  }
  if ( *((u32 *)state + 20) != 7 && *((u32 *)state + 20) != 2 )
    return result;
  if ( *((u32 *)state + 6) <= *((u32 *)state + 15) )
  {
    if ( *((u64 *)state + 12) == 0
      || (u32)(result = (**((u8 (***)(s64))state + 12))(v9)) != 0 )
    {
      v14 = *((u64 *)state + 41);
      v15 = ship;
      v16 = 0;
      return starship__on_complete((s64)(v14), (starship *)(v15), (int)(v16));
    }
    return result;
  }
  v32 = *((u64 *)state + 37);
  v33 = *((int *)state + 21);
  v34 = &v50[2 * *((int *)state + 21)];
  v50[0] = v10;
  v50[1] = v10 + 2048;
  ss2_regs_set_dma_size((s64)(v32), (s64)(*((u64 *)v34 + 1)), (int)(v50[v33]));
  if ( *((u32 *)state + 15) != 0 )
  {
    *(u32 *)(*((u64 *)state + 19) + 24LL) = *((u32 *)state + 16) << 9;
    *((u32 *)state + 20) = 2;
    *((u32 *)state + 15) += *((u32 *)state + 16);
    if ( *((u32 *)state + 6) <= *((u32 *)state + 15) )
    {
      state[2436] = 0;
      m_proto = *((s64 **)state + 38);
      v18 = 0;
      m_cmd_regs = *((u64 *)state + 19);
      return ss_transfer((s64 *)(m_proto), (s64)(m_cmd_regs), (int)(v18));
    }
    state[2436] = 1;
    v40 = 0;
    ss_transfer((s64 *)(*((s64 **)state + 38)), (s64)(*((u64 *)state + 19)), 1);
  }
  else
  {
    v40 = 1;
    *((u32 *)state + 20) = 1;
    *(u64 *)(v9 + 8496) = *(u64 *)&v50[2 * *((int *)state + 21) + 2];
    v47 = *((u64 *)state + 2);
    v48 = *((ss_cmd **)state + 40);
    *(u32 *)(v9 + 8512) = *((u32 *)state + 6);
    v49 = *((u32 *)state + 21);
    *(u64 *)(v9 + 8504) = v47;
    result = ss_cmd_write_dma((ss_cmd *)(v48), (s64)(*(u64 *)&v50[2 * v49 + 2]), (int)(*((u64 *)state + 2)), (int)((u16)*((u32 *)state + 6)));
    *((u32 *)state + 15) += *((u32 *)state + 16);
    *(u32 *)(*((u64 *)state + 19) + 24LL) = *((u32 *)state + 16) << 9;
    if ( *((u32 *)state + 6) <= *((u32 *)state + 15) )
      return result;
  }
  v42 = *((u32 *)state + 6) - *((u32 *)state + 15);
  if ( v42 > 4 )
    v42 = 4;
  *((u32 *)state + 16) = v42;
  v43 = ((u64)&starship__on_edec_done);
  *((u32 *)state + 21) ^= 1u;
  *((u64 *)state + 27) = *((u64 *)state + 2) + *((unsigned int *)state + 15);
  *((u32 *)state + 56) = *((u32 *)state + 16);
  v44 = *((unsigned int *)state + 15);
  LODWORD(v44) = (u32)v44 << 9;
  *((u64 *)state + 21) = *((u64 *)state + 4) + v44;
  *((u32 *)state + 44) = 0;
  *((u64 *)state + 24) = *(u64 *)&v50[2 * *((int *)state + 21) + 2];
  *((u32 *)state + 50) = 0;
  *((u32 *)state + 57) = 512;
  *((u32 *)state + 64) = 0;
  *((u32 *)state + 66) = 0;
  *((u32 *)state + 72) = *((u32 *)state + 22);
  *((u32 *)state + 65) = 1;
  *((u64 *)state + 30) = v43;
  *((u64 *)state + 31) = ship;
  result = (s64)((encdec_device *)(*((u64 *)state + 42)))->queue_storage((encdec_request *)((state + 168)));
  if ( (u32)result != 0 )
  {
    *((u32 *)state + 65) = 2;
    if ( v40 == 0 && state[2362] == 0 )
    {
      _R3 = (__typeof__(_R3))__mfpir();
      v46 = (s64)sub_2BF304((long)((unsigned int)_R3));
      _R9 = *(u64 *)v46;
      *((u64 *)state + 44) = *(u64 *)(*(u64 *)v46 + 40LL) + 0x480;
      v29 = *((u64 **)state + 43);
      do
        _R9 = (__typeof__(_R9))__mftb();
      while ( (u32)_R9 == 0 );
      goto LABEL_39;
    }
  }
  return result;
}

static inline void copy_emmc_response(volatile starship_state *st)
{
  __builtin_memcpy((void *)(st->m_real_addr + ((ss_taskfile *)st->m_cmd_regs)->m_size),
                   (const void *)&st->m_emmc_resp0, 20);
}

void starship__intr_command_result(s64 result, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;
  u16 *buf = 0;

  if ( ((ss_taskfile *)st->m_cmd_regs)->m_ext != 1 )
    buf = (u16 *)ship->m_result_buf;
  if ( st->m_error == 0 )
  {
    if ( st->m_stage == 1 )
    {
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
      st->m_stage = 2;
    }
    else if ( st->m_stage == 2 )
    {
      if ( ((ss_taskfile *)st->m_cmd_regs)->m_ext != 1 )
        ss_get_result((s64 *)st->m_proto, buf);
      else
        copy_emmc_response(st);
      if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
        starship__on_complete(st->m_self, ship, 0);
    }
    return;
  }
  if ( ((ss_taskfile *)st->m_cmd_regs)->m_ext != 1 )
    ss_get_result((s64 *)st->m_proto, buf);
  else
    copy_emmc_response(st);
  if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
    starship__on_complete(st->m_self, ship, 0x2050000);
}

void starship__intr_command_result_timed(s64 result, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;
  u16 *buf = 0;

  if ( ((ss_taskfile *)st->m_cmd_regs)->m_ext != 1 )
    buf = (u16 *)ship->m_result_buf;
  if ( st->m_error == 0 )
  {
    if ( st->m_stage == 4 )
    {
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
      ss_taskfile *tf = (ss_taskfile *)st->m_cmd_regs;
      st->m_done++;
      tf->m_buffer += 512;
      if ( st->m_nsec <= st->m_done )
        st->m_stage = 5;
    }
    else if ( st->m_stage == 5 )
    {
      if ( ((ss_taskfile *)st->m_cmd_regs)->m_ext != 1 )
        ss_get_result((s64 *)st->m_proto, buf);
      else
        copy_emmc_response(st);
      if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
        starship__on_complete(st->m_self, ship, 0);
    }
    return;
  }
  if ( ((ss_taskfile *)st->m_cmd_regs)->m_ext == 1 )
    copy_emmc_response(st);
  else
    ss_get_result((s64 *)st->m_proto, buf);
  u8 ok = 1;
  if ( (result_hook)st->m_on_done != 0 )
    ok = ((result_hook)st->m_on_done)(result);
  int status;
  if ( st->m_scenario == 14 )
    status = 0x2030C00;
  else if ( st->m_scenario == 13 )
    status = 0x2031100;
  else
  {
    (void)st->m_scenario;
    status = -1;
  }
  if ( ok != 0 )
    starship__on_complete(st->m_self, ship, status);
}

void starship__intr_nand_edec_write(s64 result, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_edec_kind == 1 )
  {
    st->m_edec_pending = 1;
    return;
  }
  if ( st->m_edec_kind == 2 )
  {
    st->m_edec_kind = 1;
    ss2_regs_write_44012(st->m_regs, 12);
    st->m_edec_70 = 0;
    if ( ((encdec_device *)st->m_encdec)->queue_storage((encdec_request *)&ship->m_edec_usr_addr) == 0 )
      return;
    st->m_edec_kind = 2;
    arm_edec_timer(st);
    return;
  }
  if ( st->m_error == 0 )
  {
    if ( st->m_stage == 1 )
    {
      st->m_edec_kind = 1;
      st->m_edec_done = (u64)&starship__on_nand_edec_done;
      st->m_edec_done_arg = (u64)ship;
      ss2_regs_write_44012(st->m_regs, 12);
      st->m_edec_70 = 0;
      if ( ((encdec_device *)st->m_encdec)->queue_storage((encdec_request *)&ship->m_edec_usr_addr) != 0 )
      {
        st->m_edec_kind = 2;
        arm_edec_timer(st);
        return;
      }
      st->m_stage = 2;
    }
    else if ( st->m_stage == 2 )
    {
      if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
        starship__on_complete(st->m_self, ship, 0);
    }
    return;
  }
  if ( (int)st->m_retries <= 2 )
  {
    st->m_retries++;
    st->m_stage = 1;
    ss_cmd_write_dma((ss_cmd *)st->m_cmd, st->m_ea, st->m_lsn, (u16)st->m_nsec);
    return;
  }
  if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
    starship__on_complete(st->m_self, ship, 0x2030C00);
}

void starship__intr_nand_edec_read(s64 result, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_edec_kind == 1 )
  {
    st->m_edec_pending = 1;
    return;
  }
  if ( st->m_edec_kind == 2 )
  {
    st->m_edec_kind = 1;
    int rc = ((encdec_device *)st->m_encdec)->queue_storage((encdec_request *)&ship->m_edec_usr_addr);
    if ( rc == 0 )
    {
      arm_edec_timer(st);
      return;
    }
    if ( rc == -10 )
    {
      st->m_edec_kind = 2;
      arm_edec_timer(st);
      return;
    }
    st->m_edec_kind = 0;
    st->m_edec_result = rc;
  }
  if ( st->m_error != 0 || st->m_edec_result != 0 )
  {
    st->m_more = 0;
    if ( st->m_stage != 6 )
    {
      st->m_stage = 6;
      ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
      return;
    }
    edec_read_failed(st, ship, result);
    return;
  }
  if ( st->m_stage == 1 )
  {
    st->m_more = 1;
    ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
    st->m_stage = 2;
  }
  else if ( st->m_stage == 2 )
  {
    st->m_edec_lbn = st->m_lsn + st->m_done;
    st->m_edec_num = st->m_chunk;
    st->m_edec_usr_addr = st->m_unused_20 + (st->m_done << 9);
    st->m_edec_usr_offset = 0;
    st->m_edec_dsc_addr = 0;
    st->m_edec_dsc_offset = 0;
    st->m_done += st->m_chunk;
    if ( st->m_nsec <= st->m_done )
    {
      st->m_stage = 3;
      st->m_more = 0;
      ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
    }
    else
    {
      u32 n = st->m_nsec - st->m_done;
      if ( n > 4 )
        n = 4;
      st->m_chunk = n;
      ss2_regs_set_dma_size(st->m_regs, st->m_ea + (st->m_done << 9), st->m_sb_addr + (st->m_done << 9));
      ((ss_taskfile *)st->m_cmd_regs)->m_size = st->m_chunk << 9;
      st->m_stage = 2;
      if ( st->m_nsec <= st->m_done + st->m_chunk )
        st->m_more = 0;
      ss_transfer((s64 *)st->m_proto, (ss_taskfile *)st->m_cmd_regs, 0);
    }
    st->m_edec_secsize = 512;
    st->m_edec_result = 0;
    st->m_edec_ss_io_count = 1;
    st->m_edec_xts = 0;
    st->m_edec_kind = 1;
    st->m_edec_done = (u64)&starship__on_edec_done;
    st->m_edec_done_arg = (u64)ship;
    if ( ((encdec_device *)st->m_encdec)->queue_storage((encdec_request *)&st->m_edec_usr_addr) != 0 )
      st->m_edec_kind = 2;
  }
  else if ( st->m_stage == 3 )
  {
    if ( (result_hook)st->m_on_done == 0 || ((result_hook)st->m_on_done)(result) != 0 )
      starship__on_complete(st->m_self, ship, 0);
  }
  else if ( st->m_stage == 6 )
  {
    if ( (int)st->m_retries <= 2 )
    {
      st->m_retries++;
      st->m_stage = 1;
      st->m_ea = st->m_unused_20;
      st->m_done = 0;
      st->m_stage = 1;
      u32 n = 4;
      if ( st->m_nsec <= 4 )
        n = st->m_nsec;
      st->m_chunk = n;
      st->m_edec_lbn = st->m_lsn;
      st->m_edec_num = st->m_chunk;
      st->m_edec_usr_addr = st->m_unused_20;
      st->m_edec_usr_offset = 0;
      st->m_edec_dsc_addr = 0;
      st->m_edec_dsc_offset = 0;
      ss2_regs_set_dma_size(st->m_regs, st->m_ea, st->m_sb_addr);
      if ( (int)ss_cmd_read_dma(((starship *)result)->m_cmd_obj, st->m_ea, st->m_lsn, (u16)st->m_chunk) == 0 )
        return;
    }
    edec_read_failed(st, ship, result);
  }
}

void starship__on_edec_done(starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;
  spin_lock::guard g((spin_lock *)&((starship *)st->m_self)->m_intr_lock);

  __lwsync();
  st->m_edec_kind = 0;
  (void)st->m_edec_result;
  if ( st->m_edec_pending != 0 )
  {
    st->m_edec_pending = 0;
    switch ( st->m_scenario )
    {
      case 7:
        starship__intr_nand_edec_read(st->m_self, ship);
        return;
      case 20:
        starship__intr_emmc_edec_read(st->m_self, ship, 1);
        return;
      case 21:
        starship__intr_emmc_edec_write(st->m_self, ship, 1);
        return;
      case 25:
        starship__intr_emmc_edec_ext_write(st->m_self, ship, 1);
        return;
    }
  }
}

static inline void nand_edec_next(volatile starship_state *st, starship *ship)
{
  switch ( st->m_scenario )
  {
    case 7:
      starship__intr_nand_edec_read(st->m_self, ship);
      return;
    case 8:
      starship__intr_nand_edec_write(st->m_self, ship);
      return;
  }
}

void starship__on_nand_edec_done(starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;
  spin_lock::guard g((spin_lock *)&((starship *)st->m_self)->m_intr_lock);

  __lwsync();
  st->m_edec_kind = 0;
  if ( st->m_edec_result == 0 )
  {
    if ( st->m_edec_70 != 0 )
    {
      st->m_edec_pending = 0;
      ss2_interrupt_status(st->m_regs, (starship_state *)st);
      nand_edec_next(st, ship);
    }
    else if ( st->m_edec_pending != 0 )
    {
      st->m_edec_pending = 0;
      nand_edec_next(st, ship);
    }
    return;
  }
  st->m_error = st->m_edec_result;
  st->m_edec_pending = 0;
  switch ( st->m_scenario )
  {
    case 7:
      starship__intr_nand_edec_read(st->m_self, ship);
      return;
    case 8:
      sw_reset_ptcl((s64 *)st->m_proto);
      starship__intr_nand_edec_write(st->m_self, ship);
      return;
  }
}

void starship__intr_nand_rw(s64 a1, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_error == 0 )
  {
    if ( st->m_stage == 1 )
    {
      ss_transfer((s64 *)st->m_proto, (s64)st->m_cmd_regs, 0);
      st->m_stage = 2;
    }
    else if ( st->m_stage == 2 )
    {
      if ( st->m_scenario == 1 )
      {
        st->m_stage = 3;
        ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
      }
      else if ( (done_hook)st->m_on_done == 0 || ((done_hook)st->m_on_done)() != 0 )
        starship__on_complete(st->m_self, ship, 0);
    }
    else if ( st->m_stage == 3 )
    {
      if ( (done_hook)st->m_on_done == 0 || ((done_hook)st->m_on_done)() != 0 )
        starship__on_complete(st->m_self, ship, 0);
    }
    else if ( st->m_stage == 6 )
    {
      if ( (int)st->m_retries <= 2 )
      {
        ++st->m_retries;
        st->m_stage = 1;
        ss_cmd_read_dma((ss_cmd *)st->m_cmd, (s64)st->m_ea, st->m_lsn, (u16)st->m_nsec);
      }
      else
      {
      failed:
        if ( (done_hook)st->m_on_done == 0 || (st->m_error = 0x2031100, ((done_hook)st->m_on_done)() != 0) )
          starship__on_complete(st->m_self, ship, 0x2031100);
      }
    }
  }
  else if ( st->m_scenario == 3 )
  {
    if ( (int)st->m_retries <= 2 )
    {
      ++st->m_retries;
      st->m_stage = 1;
      ss_cmd_write_dma((ss_cmd *)st->m_cmd, (s64)st->m_ea, st->m_lsn, (u16)st->m_nsec);
    }
    else if ( (done_hook)st->m_on_done == 0 || ((done_hook)st->m_on_done)() != 0 )
      starship__on_complete(st->m_self, ship, 0x2030C00);
  }
  else if ( st->m_stage == 6 )
    goto failed;
  else
  {
    st->m_stage = 6;
    ss_cmd_0c((ss_cmd *)st->m_cmd, 0);
  }
}

typedef u8 (*command_hook)(starship *);

void starship__intr_command(s64 a1, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  if ( st->m_error == 0 )
  {
    if ( st->m_stage == 4 )
    {
      ss_taskfile *tf = (ss_taskfile *)st->m_cmd_regs;
      u64 off = st->m_done << 9;
      s64 *proto = (s64 *)st->m_proto;
      s64 regs = (s64)st->m_cmd_regs;
      tf->m_buffer += off;
      ss_transfer(proto, regs, 0);
      ++st->m_done;
      if ( st->m_nsec <= st->m_done )
        st->m_stage = 5;
    }
    else if ( st->m_stage == 5 )
    {
      if ( (command_hook)st->m_on_done == 0 || ((command_hook)st->m_on_done)(ship) != 0 )
        starship__on_complete(st->m_self, ship, 0);
    }
  }
  else
  {
    u8 done = 1;
    if ( (command_hook)st->m_on_done != 0 )
      done = ((command_hook)st->m_on_done)(ship);
    int err;
    if ( st->m_scenario == 4 )
      err = 0x2030C00;
    else if ( st->m_scenario == 2 )
      err = 0x2031100;
    else if ( st->m_scenario == 11 )
      err = -1;
    else
      err = -1;
    if ( done != 0 )
      starship__on_complete(st->m_self, ship, err);
  }
}

void starship__intr_exec(s64 unused, starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;

  switch ( st->m_scenario )
  {
    case 0:
      return;
    case 1:
    case 3:
      starship__intr_nand_rw(st->m_self, ship);
      return;
    case 2:
    case 4:
    case 11:
      starship__intr_command(st->m_self, ship);
      return;
    case 7:
      starship__intr_nand_edec_read(st->m_self, ship);
      return;
    case 8:
      starship__intr_nand_edec_write(st->m_self, ship);
      return;
    case 12:
      starship__intr_command_result(st->m_self, ship);
      return;
    case 13:
    case 14:
    case 15:
      starship__intr_command_result_timed(st->m_self, ship);
      return;
    case 20:
      starship__intr_emmc_edec_read(st->m_self, ship, 0);
      return;
    case 21:
      starship__intr_emmc_edec_write(st->m_self, ship, 0);
      return;
    case 22:
    case 23:
      starship__intr_emmc_rw(st->m_self, ship);
      return;
    case 24:
      starship__intr_emmc_ext_write(st->m_self, ship);
      return;
    case 25:
      starship__intr_emmc_edec_ext_write(st->m_self, ship, 0);
      return;
  }
  console_puts("##### StarShip ERROR\n");
  console_puts("unknown scenario: ");
  put_long(st->m_scenario);
  console_puts("\n");
  console_puts("       stage: ");
  put_long(st->m_stage);
  console_puts("\n");
  console_puts("intr_exec proto: ");
  put_long(st->m_scenario);
  console_puts(" lsn:");
  put_long(st->m_lsn);
  console_puts(" nsec:");
  put_long(st->m_nsec);
  console_puts(" ea:");
  put_long(st->m_ea);
  console_puts(" sb:");
  put_long(st->m_sb_addr);
  console_puts("\n");
}

static inline void starship_issue_head(starship *ship, s64 lpar, s64 lsn, unsigned int nsec, s64 ea, u64 real, int flags, s64 *tag)
{
  s64 t = *tag;
  ship->m_slots[ship->m_queue_head].m_state = STARSHIP_SLOT_RUNNING;
  ship->m_slots[ship->m_queue_head].m_tag = t;
  ship->m_real_addr = real;
  starship__issue_rw(ship, lsn, nsec, ea, real, flags, *tag, lpar);
}

static inline int starship_queue_rw(starship *ship, s64 lpar, s64 lsn, unsigned int nsec, s64 ea, int flags, s64 *tag)
{
  u64 real = 0;
  if ( flags >= 0 )
  {
    if ( ((storage_device *)ship)->translate_current(ea, nsec << 9, &real) != 0 )
      real = ea;
  }
  if ( ship->m_slots[ship->m_queue_head].m_state == STARSHIP_SLOT_FREE )
  {
    starship_issue_head(ship, lpar, lsn, nsec, ea, real, flags, tag);
    return 0;
  }
  u32 i = ship->m_queue_head;
  u32 cur;
  for ( int n = 16; ; )
  {
    cur = i++;
    if ( ship->m_slots[cur].m_state == STARSHIP_SLOT_FREE )
      break;
    if ( i > 15 )
      i = 0;
    if ( --n == 0 )
      return -9;
  }
  ship->m_slots[cur].m_state = STARSHIP_SLOT_QUEUED;
  ship->m_slots[cur].m_kind = 1;
  ship->m_slots[cur].m_rw.m_lsn = lsn;
  ship->m_slots[cur].m_rw.m_nsec = nsec;
  ship->m_slots[cur].m_rw.m_ea = ea;
  ship->m_slots[cur].m_rw.m_flags = flags;
  ship->m_slots[cur].m_rw.m_real = real;
  ship->m_slots[cur].m_tag = *tag;
  ship->m_slots[cur].m_lpar = lpar;
  __lwsync();
  return 0;
}

int starship__start_rw(starship *ship, s64 lpar, s64 lsn, unsigned int nsec, s64 ea, int flags, s64 *tag)
{
  int rc;
  if ( __builtin_expect(ea == 0, 0) && flags >= 0 )
    rc = -17;
  else if ( nsec == 0 )
  {
    ((storage_device *)ship)->on_complete(*tag, 0);
    rc = 0;
  }
  else if ( t_hv_thread.m_thread->m_thread == (int)ship->m_lock_owner && ship->m_lock_held != 0 )
    rc = starship_queue_rw(ship, lpar, lsn, nsec, ea, flags, tag);
  else
  {
    spin_lock::guard g((spin_lock *)&ship->m_intr_lock);
    rc = starship_queue_rw(ship, lpar, lsn, nsec, ea, flags, tag);
  }
  return rc;
}

s64 starship__nor_edec_step(s64 a1, starship *ship)
{
  u64 _R3;
  u64 _R9;
  char *state;
  s64 result;
  s64 v5;
  u64 *v7;
  s64 v9;
  u64 *v10;
  s64 *v11;

  state = ship->m_state;
  if ( ship->m_edec_kind != 2 )
  {
    if ( ship->m_edec_result != 0 )
      return starship__on_complete((s64)(ship->m_self), ship, 14);
    if ( ship->m_stage != 1 )
      return starship__on_complete((s64)(ship->m_self), ship, 0);
    ship->m_stage = 2;
    ship->m_edec_lbn = ship->m_lsn;
    ship->m_edec_num = ship->m_nsec;
    ship->m_edec_secsize = 512;
    ship->m_edec_result = 0;
    ship->m_edec_usr_addr = ship->m_ea;
    ship->m_edec_usr_offset = 0;
    ship->m_edec_usr_lpar = ship->m_lpar;
    ship->m_edec_dsc_addr = ship->m_ea;
    ship->m_edec_dsc_offset = 0;
    ship->m_edec_dsc_lpar = ship->m_lpar;
    ship->m_edec_ss_io_count = 0;
    ship->m_edec_xts = 0;
    ship->m_edec_64 = 0;
    ship->m_edec_ss_sb_addr = 0;
    ship->m_edec_enc_or_dec = 0;
    ship->m_edec_key = 1;
    ship->m_edec_kind = 1;
    result = (s64)((encdec_device *)(ship->m_encdec))->queue_storage((encdec_request *)(&ship->m_edec_usr_addr));
    if ( (u32)result == 0 )
      return result;
    *((u32 *)state + 65) = 2;
    if ( state[2362] != 0 )
      return result;
    _R3 = (__typeof__(_R3))__mfpir();
    v9 = (s64)sub_2BF304((long)((unsigned int)_R3));
    _R9 = *(u64 *)v9;
    *((u64 *)state + 44) = *(u64 *)(*(u64 *)v9 + 40LL) + 0x480;
    v7 = *((u64 **)state + 43);
    do
      _R9 = (__typeof__(_R9))__mftb();
    while ( (u32)_R9 == 0 );
LABEL_17:
    v10 = *((u64 **)state + 44);
    v11 = *((s64 **)state + 43);
    *v7 = _R9 + 2000LL * *((u64 *)state + 15);
    result = (timer_list_add((void *)(v10), (void *)(v11)), 0);
    state[2362] = 1;
    return result;
  }
  result = (s64)((encdec_device *)(ship->m_encdec))->queue_storage((encdec_request *)(&ship->m_edec_usr_addr));
  if ( (u32)result == 0 )
  {
    *((u32 *)state + 65) = 1;
    return result;
  }
  *((u32 *)state + 65) = 2;
  if ( state[2362] == 0 )
  {
    _R3 = (__typeof__(_R3))__mfpir();
    v5 = (s64)sub_2BF304((long)((unsigned int)_R3));
    _R9 = *(u64 *)v5;
    *((u64 *)state + 44) = *(u64 *)(*(u64 *)v5 + 40LL) + 0x480;
    v7 = *((u64 **)state + 43);
    do
      _R9 = (__typeof__(_R9))__mftb();
    while ( (u32)_R9 == 0 );
    goto LABEL_17;
  }
  return result;
}

void starship__on_timeout(starship *ship)
{
  volatile starship_state *st = (starship_state *)ship->m_state;
  spin_lock::guard g((spin_lock *)&((starship *)st->m_self)->m_intr_lock);

  __lwsync();
  st->m_edec_timer_armed = 0;
  if ( st->m_flash_type == 2 )
  {
    starship__nor_edec_step(st->m_self, ship);
    return;
  }
  switch ( st->m_scenario )
  {
    case 7:
      starship__intr_nand_edec_read(st->m_self, ship);
      break;
    case 8:
      starship__intr_nand_edec_write(st->m_self, ship);
      break;
    case 20:
      starship__intr_emmc_edec_read(st->m_self, ship, 1);
      break;
    case 21:
      starship__intr_emmc_edec_write(st->m_self, ship, 1);
      break;
    case 25:
      starship__intr_emmc_edec_ext_write(st->m_self, ship, 1);
      break;
  }
}

s64 starship__on_nor_edec_done(starship *ship)
{
  starship_state *st = (starship_state *)ship->m_state;
  spin_lock::guard g((spin_lock *)&((starship *)st->m_self)->m_intr_lock);

  __lwsync();
  return starship__nor_edec_step(st->m_self, ship);
}
