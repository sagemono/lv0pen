#define DMA_BUFF_MAP_INT
#define SS2_CTRL_UNIT
#include "iosys_sb_flash.h"
#include "iosys_device.h"
#include "iosys_ioif.h"
#include "iosys_sb_epcic.h"
#include "console.h"
#include "cellos_std.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;
static second_unit s_second_unit;

extern char g_3699b0[];

s64 ss2_nor_timeout(starship_state *st);
s64 ss2_nor_interrupt(volatile starship_state *st);
void ss2_timeout(volatile starship_state *st);
s64 interrupt_handler_dma(volatile starship_state *st);
s64 interrupt_handler_ss(volatile starship_state *st);
s64 interrupt_handler_ebus(volatile starship_state *st);

static inline u64 ss2_tb()
{
  u64 tb;

  do
    __asm__ volatile("mftb %0" : "=r"(tb));
  while ( __builtin_expect((u32)tb == 0, 0) );
  return tb;
}

void ss2_arm_timeout(ss2_regs *regs, u64 usec)
{
  if ( ((starship_state *)regs->m_state)->m_timer_armed == 0 )
  {
    u64 *timer;

    regs->m_timer_list = patac_cpu_timers();
    timer = (u64 *)regs->m_timer;
    *timer = ss2_tb() + ((starship_state *)regs->m_state)->m_tb_per_usec * usec;
    timer_list_add(regs->m_timer_list, timer);
    ((starship_state *)regs->m_state)->m_timer_armed = 1;
  }
}

void ss2_rearm_nor_timeout(ss2_regs *regs, u64 usec)
{
  u64 *timer;

  if ( ((starship_state *)regs->m_state)->m_nor_timer_armed != 0 )
    timer_list_remove(regs->m_nor_timer_list, (void *)regs->m_nor_timer);
  regs->m_nor_timer_list = patac_cpu_timers();
  timer = (u64 *)regs->m_nor_timer;
  *timer = ss2_tb() + ((starship_state *)regs->m_state)->m_tb_per_usec * usec;
  timer_list_add(regs->m_nor_timer_list, timer);
  ((starship_state *)regs->m_state)->m_nor_timer_armed = 1;
}

s64 ss2_nor_timeout(starship_state *st)
{
  if ( st->m_nor_waiting == 0 )
  {
    console_puts("NOR Flash Timeout 10(sec)\n");
    console_puts(" Stg :0x");
    g_console.set_base(16);
    put_long((int)st->m_nor_stage);
    console_puts("\n");
    console_puts(" Sce :0x");
    g_console.set_base(16);
    put_long((int)st->m_nor_op);
    console_puts("\n");
  }
  spin_lock::guard g((spin_lock *)(st->m_self + 8488));
  __lwsync();
  volatile starship_state *v = st;
  v->m_nor_timer_armed = 0;
  return nor_flash_continue((s64)v->m_sp_tp, st);
}

int dma_buff_map(s64 regs, s64 ea, s64 lpar, u64 size, s64 *sb_addr)
{
  *sb_addr = ((iosys_device *)((ss2_regs *)regs)->m_device)->bus_of(lpar, ea);
  u64 len = ((iosys_device *)((ss2_regs *)regs)->m_device)->contiguous_of(lpar, ea);
  int rc = -4;
  if ( *sb_addr != 0 && len != 0 )
  {
    rc = -13;
    if ( len >= size )
    {
      int *log_level = (int *)g_3699b0;
      if ( *log_level > 0 )
      {
        console_puts("DMA_Buff::EA_Addr:       0x");
        g_console.set_base(16);
        put_long(ea);
        console_puts("\n");
      }
      if ( *log_level > 0 )
      {
        console_puts("DMA_Buff::EA_region_Size:0x");
        g_console.set_base(16);
        put_long(len);
        console_puts("\n");
      }
      if ( *log_level > 0 )
      {
        console_puts("DMA_Buff::SB_Buff_Addr:  0x");
        g_console.set_base(16);
        put_long(*sb_addr);
        console_puts("\n");
      }
      rc = 0;
    }
  }
  return rc;
}

s64 ss2_nor_interrupt(volatile starship_state *st)
{
  spin_lock::guard g((spin_lock *)(st->m_self + 8488));
  __lwsync();
  ss2_regs *regs = (ss2_regs *)st->m_regs;
  if ( ((volatile starship_state *)regs->m_state)->m_nor_timer_armed == 0 )
  {
    nor_flash_continue((s64)st->m_sp_tp, (starship_state *)st);
    return 0;
  }
  timer_list_remove(regs->m_nor_timer_list, (void *)regs->m_nor_timer);
  ((volatile starship_state *)regs->m_state)->m_nor_timer_armed = 0;
  nor_flash_continue((s64)st->m_sp_tp, (starship_state *)st);
  return 0;
}

void ss2_timeout(volatile starship_state *st)
{
  console_puts("FLASH Memory (SS2) TimeOut\n");
  console_puts(" Scenario:");
  put_long((int)((volatile u32 *)&st->m_retries_scenario)[1]);
  console_puts(" Stage:");
  put_long((int)st->m_stage);
  console_puts("\n");
  console_puts(" CMD:");
  g_console.set_base(16);
  put_long((u16)((sb_reg_block *)((ss2_regs *)st->m_regs)->m_reg_block)->read16(278540));
  console_puts(" STATUS:");
  g_console.set_base(16);
  put_long((u16)((sb_reg_block *)((ss2_regs *)st->m_regs)->m_reg_block)->read16(278542));
  console_puts(" INTREG:");
  g_console.set_base(16);
  put_long((u16)((sb_reg_block *)((ss2_regs *)st->m_regs)->m_reg_block)->read16(278544));
  console_puts(" INTENREG:");
  g_console.set_base(16);
  put_long((u16)((sb_reg_block *)((ss2_regs *)st->m_regs)->m_reg_block)->read16(278546));
  console_puts("\n");
  if ( ((ss2_regs *)st->m_regs)->m_use_core != 0 )
  {
    u32 status = *(volatile u32 *)(*(u64 *)(*(u64 *)(((ss2_regs *)st->m_regs)->m_core + 32) + 48) | 0x8000000000000000UL);
    u32 mask = *(volatile u32 *)((*(u64 *)(*(u64 *)(((ss2_regs *)st->m_regs)->m_core + 32) + 48) + 4) | 0x8000000000000000UL);
    console_puts("Ebus int_status:");
    g_console.set_base(16);
    put_long(status);
    console_puts(" mask:");
    g_console.set_base(16);
    put_long(mask);
    console_puts("\n");
    dump_interrupts(41);
  }
  else
    dump_interrupts(41);
  console_puts(" BAD_BLOCK: Default:");
  g_console.set_base(10);
  put_long(st->m_bad_blocks_after_format);
  console_puts(" Low format after:");
  g_console.set_base(10);
  put_long(st->m_bad_blocks_default);
  console_puts("\n");
  console_puts(" FW_revision:");
  console_puts((const char *)&st->pad_90c[12]);
  console_puts(" OPT_infomation:0x");
  g_console.set_base(16);
  int info = st->m_option_info0;
  put_long(info);
  console_puts(" 0x");
  g_console.set_base(16);
  info = st->m_option_info1;
  put_long(info);
  console_puts("\n");
}

void ss2_select_flash(ss2_regs *regs, int mode, int chip)
{
    if (mode == 2) {
        ((sb_reg_block *)regs->m_reg_block)->read16(0x44044);
        ((sb_reg_block *)regs->m_reg_block)->write16(0x44044, 17);
        __eieio();
        ((sb_core *)regs->m_core)->write_40(3);
        return;
    }
    u32 v, w;
    if (chip == -1 || mode == 0) {
        if (regs->m_use_core != 0) {
            if (mode != 0)
                v = 769;
            else
                v = 515;
            goto core;
        }
        if (mode != 0)
            w = 0x204408;
        else
            w = 0x202048;
    } else {
        v = (chip << 8) | 1;
        if (regs->m_use_core != 0)
            goto core;
        w = (chip << 12) | 0x200408;
    }
    ((sb_bridge *)regs->m_bridge)->write_window_mask(w);
    return;
core:
    ((sb_core *)regs->m_core)->write_40(v);
}

s64 ss2_interrupt_status(s64 result, starship_state *st)
{
  s64 v3;
  u16 v4;
  u16 v6;
  int *v7;
  s32 v8;
  const char *v11;
  unsigned int v12;
  const char *v13;
  u64 m_proto;
  s64 v15;
  s64 v16;
  s64 v17;
  s64 v18;
  s64 v19;
  void *v21;
  u16 v22;
  u16 v26;
  u16 v28;
  u16 v30;
  const char *v32;
  u16 v38;
  s64 v39;
  u16 v40;
  s64 v41;
  u16 v42;
  s64 v43;
  u16 v44;
  s64 v45;
  u16 v46;
  s64 v47;
  u16 v48;
  s64 v49;
  u16 v50;
  s64 v51;
  u16 v52;
  s64 v53;
  u16 v54;
  s64 v55;
  u16 v56;
  u16 v57;
  u16 v58;
  u16 v59;
  u16 v60;
  u16 v61;
  u16 v62;
  u16 v63;

  st->m_error = 0;
  v3 = result;
  if ( st->m_timer_armed != 0 )
  {
    result = timer_list_remove((void *)(*(u64 **)(st->m_regs + 88)), (void *)(*(u64 *)(st->m_regs + 80)));
    st->m_timer_armed = 0;
  }
  if ( st->m_more == 0 )
  {
    v4 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278544);
    ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->write16(278544, (s16)(v4));
    __eieio();
    result = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278542);
    v6 = result;
    __eieio();
    v7 = ((int *)(u64)g_3699b0);
    v8 = v4;
    if ( *v7 > 0 )
    {
      console_puts("StarShip Interrupt: Status ");
      g_console.set_base(16);
      put_long(v4);
      v11 = "\n";
      console_puts(v11);
      if ( *v7 > 0 )
      {
        console_puts("######StarShip: Stage ");
        put_long((int)st->m_stage);
        console_puts(v11);
      }
    }
    __lwsync();
    if ( (v8 & 8) != 0 )
    {
      v12 = v6;
      v13 = "FLASH Memory (SS2) ERROR CMD: 0x";
      st->m_error = -1;
      st->m_err_status = v6;
      st->m_err_intreg = v8;
      m_proto = st->m_proto;
      v15 = *(u64 *)(m_proto + 8);
      *(u8 *)(m_proto + 88) = 1;
      v16 = *(u64 *)(m_proto + 40);
      v17 = *(u64 *)(m_proto + 16);
      v18 = *(u64 *)(m_proto + 24);
      v19 = *(u64 *)(m_proto + 32);
      *(u64 *)(m_proto + 48) = v15;
      *(u64 *)(m_proto + 56) = v17;
      *(u64 *)(m_proto + 80) = v16;
      *(u64 *)(m_proto + 64) = v18;
      *(u64 *)(m_proto + 72) = v19;
      console_puts(v13);
      v21 = ((void *)((u64)&g_console));
      g_console.set_base(16);
      v22 = ((sb_reg_block *)((s64)(*(u64 *)(st->m_regs + 40))))->read16(278540);
      put_long(v22);
      console_puts(" STATUS: 0x");
      g_console.set_base(16);
      put_long(v6);
      console_puts(" INTREG: 0x");
      g_console.set_base(16);
      put_long(v8);
      console_puts(" ADR_HIGH: 0x");
      g_console.set_base(16);
      v26 = ((sb_reg_block *)((s64)(*(u64 *)(st->m_regs + 40))))->read16(278536);
      put_long(v26);
      console_puts(" ADR_LOW: 0x");
      g_console.set_base(16);
      v28 = ((sb_reg_block *)((s64)(*(u64 *)(st->m_regs + 40))))->read16(278538);
      put_long(v28);
      console_puts(" COUNT: 0x");
      g_console.set_base(16);
      v30 = ((sb_reg_block *)((s64)(*(u64 *)(st->m_regs + 40))))->read16(278534);
      put_long(v30);
      v32 = "\n";
      console_puts(v32);
      if ( st->m_flash_type == 3 )
      {
        v56 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278550);
        ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->write16(278542, 0);
        v57 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278624);
        v58 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278626);
        v59 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278628);
        v60 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278634);
        v61 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278636);
        ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->write16(278624, 0);
        __eieio();
        ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->write16(278626, 0);
        __eieio();
        ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->write16(278628, 0);
        __eieio();
        ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->write16(278634, 0);
        __eieio();
        ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->write16(278636, 0);
        __eieio();
        v62 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278630);
        v63 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278632);
        console_puts(" EMMC_REVISION: 0x");
        g_console.set_base(16);
        put_long(v56);
        console_puts(v32);
        console_puts(" EMMC_ERROR_INFO 0:0x");
        g_console.set_base(16);
        put_long(v57);
        console_puts(" 1:0x");
        put_long(v58);
        console_puts(" 2:0x");
        put_long(v59);
        console_puts(v32);
        console_puts(" EMMC_ERROR_INFO 3:0x");
        g_console.set_base(16);
        put_long(v60);
        console_puts(" 4:0x");
        put_long(v61);
        console_puts(v32);
        console_puts(" EMMC_EMMCMONI: 0x");
        g_console.set_base(16);
        put_long(v62);
        console_puts(" STCTRL: 0x");
        put_long(v63);
        console_puts(v32);
        st->m_emmc_error01 = (v58 << 16) | v57;
        st->m_emmc_moni_error2 = ((((v63 & 0xF00u) <= 3) | v62 & 0x1FF) << 16) | v59;
        st->m_emmc_error34 = (v61 << 16) | v60;
        result = sw_reset_ptcl((s64 *)(st->m_proto));
      }
      else
      {
        console_puts(" BAD_BLOCK: Default:");
        (g_console.set_base(10), 0);
        put_long(st->m_bad_blocks_after_format);
        console_puts(" Low format after:");
        (g_console.set_base(10), 0);
        put_long(st->m_bad_blocks_default);
        console_puts(v32);
        console_puts(" FW_revision:");
        (console_puts((const char *)(&st->pad_90c[12])), 0);
        console_puts(" OPT_infomation:0x");
        g_console.set_base(16);
        put_long(st->m_option_info0);
        console_puts(" 0x");
        g_console.set_base(16);
        put_long(st->m_option_info1);
        console_puts(v32);
      }
    }
    else
    {
      if ( (v6 & 4) != 0 )
      {
        if ( *v7 >= 0 )
          console_puts("FLASH Memory (SS2) Warning: Reading error correction occurs.\n");
        st->m_corrected = 1;
      }
      v12 = v6;
      st->m_error = 0;
    }
    if ( st->m_flash_type == 3 )
    {
      result = (s16)((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278540);
      if ( (result & 0x8000u) != 0LL )
      {
        v38 = ((sb_reg_block *)((s64)(*(u64 *)(v3 + 40))))->read16(278564);
        v39 = *(u64 *)(v3 + 40);
        st->m_emmc_resp0 = v38;
        v40 = ((sb_reg_block *)((s64)(v39)))->read16(278566);
        v41 = *(u64 *)(v3 + 40);
        st->m_emmc_resp1 = v40;
        v42 = ((sb_reg_block *)((s64)(v41)))->read16(278568);
        v43 = *(u64 *)(v3 + 40);
        st->m_emmc_resp2 = v42;
        v44 = ((sb_reg_block *)((s64)(v43)))->read16(278570);
        v45 = *(u64 *)(v3 + 40);
        st->m_emmc_resp3 = v44;
        v46 = ((sb_reg_block *)((s64)(v45)))->read16(278572);
        v47 = *(u64 *)(v3 + 40);
        st->m_emmc_resp4 = v46;
        v48 = ((sb_reg_block *)((s64)(v47)))->read16(278574);
        v49 = *(u64 *)(v3 + 40);
        st->m_emmc_resp5 = v48;
        v50 = ((sb_reg_block *)((s64)(v49)))->read16(278576);
        v51 = *(u64 *)(v3 + 40);
        st->m_emmc_resp6 = v50;
        v52 = ((sb_reg_block *)((s64)(v51)))->read16(278578);
        v53 = *(u64 *)(v3 + 40);
        st->m_emmc_resp7 = v52;
        v54 = ((sb_reg_block *)((s64)(v53)))->read16(278580);
        v55 = *(u64 *)(v3 + 40);
        st->m_emmc_resp8 = v54;
        result = (u16)((sb_reg_block *)((s64)(v55)))->read16(278582);
        st->m_emmc_resp9 = result;
      }
    }
    LODWORD(st->m_last_intreg) = v8;
    st->m_last_status = v12;
  }
  return result;
}

s64 interrupt_handler_dma(volatile starship_state *st)
{
  int *log_level = (int *)g_3699b0;
  if ( *log_level > 0 )
    console_puts("_interrupt_handler_dma Start.\n");
  {
    spin_lock::guard g((spin_lock *)(st->m_self + 8488));
    __lwsync();
    ss2_interrupt_status((s64)st->m_regs, (starship_state *)st);
    u32 use_core = ((ss2_regs *)st->m_regs)->m_use_core;
    if ( use_core != 0 )
    {
      u32 status = *(volatile u32 *)(*(u64 *)(*(u64 *)(((ss2_regs *)st->m_regs)->m_core + 32) + 48) | 0x8000000000000000UL);
      ((sb_core *)((ss2_regs *)st->m_regs)->m_core)->start();
      if ( (status & 0x40020000) != 0 )
      {
        st->m_more = 0;
        ss2_interrupt_status((s64)st->m_regs, (starship_state *)st);
        st->m_error = -1;
      }
    }
    else
    {
      int busy = ((sb_dma_page *)((ss2_regs *)st->m_regs)->m_dma_page)->status() & 0x80;
      ((sb_dma_page *)((ss2_regs *)st->m_regs)->m_dma_page)->stop();
      if ( busy != 0 )
      {
        st->m_more = 0;
        ss2_interrupt_status((s64)st->m_regs, (starship_state *)st);
        st->m_error = -1;
      }
    }
    starship__intr_exec((s64)st->m_self, (starship *)st->m_self);
    __lwsync();
  }
  if ( *log_level > 0 )
    console_puts("_interrupt_handler_dma End.\n");
  (void)st->m_regs;
  return 0;
}

s64 interrupt_handler_ss(volatile starship_state *st)
{
  if ( st->m_flash_type == 3 )
  {
    u32 status = ((sb_reg_block *)*(u64 *)(st->m_regs + 40))->read16(278544);
    if ( (status & (u16)((sb_reg_block *)*(u64 *)(st->m_regs + 40))->read16(278546)) == 0 )
      return 0;
  }
  int *log_level = (int *)g_3699b0;
  if ( *log_level > 0 )
    console_puts("_interrupt_handler SS Start.\n");
  {
    spin_lock::guard g((spin_lock *)(st->m_self + 8488));
    __lwsync();
    ss2_interrupt_status((s64)st->m_regs, (starship_state *)st);
    starship__intr_exec((s64)st->m_self, (starship *)st->m_self);
    __lwsync();
  }
  if ( *log_level > 0 )
    console_puts("_interrupt_handler SS End.\n");
  (void)st->m_regs;
  return 0;
}

s64 interrupt_handler_ebus(volatile starship_state *st)
{
  int *log_level = (int *)g_3699b0;
  if ( *log_level > 0 )
    console_puts("_interrupt_handler_ebus Start.\n");
  u32 status = *(volatile u32 *)(*(u64 *)(*(u64 *)(((ss2_regs *)st->m_regs)->m_core + 32) + 48) | 0x8000000000000000UL);
  if ( st->m_flash_type != 3 && (status & 2) != 0 )
  {
    (void)st->m_regs;
    interrupt_handler_ss(st);
  }
  if ( (status & 1) != 0 )
  {
    (void)st->m_regs;
    interrupt_handler_dma(st);
  }
  if ( *log_level > 0 )
    console_puts("_interrupt_handler_ebus End.\n");
  return 0;
}

s64 kick_dma(ss2_regs *regs, u8 dma_dir, unsigned int dma_offset, unsigned int dma_size, unsigned int more)
{
  s64 v5;
  u32 *v6;
  unsigned int v7;
  s64 v8;
  int v13;
  s64 v14;
  bool v18;
  int v19;
  int v20;
  int v21;
  int v22;
  char v23;
  s64 result;
  u32 *v25;
  s32 v26;
  s64 v27;
  char v28;
  u64 v29;

  v13 = dma_dir;
  v14 = dma_size;
  if ( *((int *)(u64)g_3699b0) > 0 )
  {
    console_puts("KickDMA dir:");
    put_long(v13);
    console_puts(" offset:");
    put_long(dma_offset);
    console_puts(" size:");
    put_long(v14);
    console_puts("\n");
  }
  if ( regs->m_use_core != 0 )
  {
    v18 = v13 == 0;
    v19 = *(u32 *)(regs->m_state + 2440) ^ 3;
    v20 = ((((v19 >> 31) - ((v19 >> 31) ^ (unsigned int)v19)) >> 17) & 0x4000) + 0x40000;
    if ( v18 )
    {
      v21 = ((sb_core *)((s64)(regs->m_core)))->irq_of((unsigned int)(dma_offset + regs->m_dma_sb_addr));
      v22 = ((sb_core *)((s64)(regs->m_core)))->block_address(0, (int)(v20));
      if ( more != 0 )
      {
        ((sb_reg_block *)((s64)(regs->m_reg_block)))->write16(278546, 0);
        __eieio();
        v23 = 1;
      }
      else
      {
        ((sb_reg_block *)((s64)(regs->m_reg_block)))->write16(278546, 12);
        __eieio();
        v23 = 0;
      }
    }
    else
    {
      v21 = ((sb_core *)((s64)(regs->m_core)))->block_address(0, (int)(v20 & 0xFC000));
      v22 = ((sb_core *)((s64)(regs->m_core)))->irq_of((unsigned int)(dma_offset + regs->m_dma_sb_addr));
      ((sb_reg_block *)((s64)(regs->m_reg_block)))->write16(278546, 0);
      __eieio();
      v23 = 1;
    }
    ((sb_core *)((s64)(regs->m_core)))->set_translation((int)(v21), (int)(v22), (int)(v14));
    result = regs->m_core;
    v25 = (u32 *)(*(u64 *)(*(u64 *)(result + 32) + 48LL) | 0x8000000000000000LL);
    *v25 = *v25;
    __sync();
    v5 = *(u64 *)(result + 32);
    v6 = (u32 *)((*(u64 *)(v5 + 48) + 4LL) | 0x8000000000000000LL);
    v7 = *v6 & 0xFFFFFFFE;
    if ( (v23 & 1) != 0 )
      v7 = *v6 | 1;
    v8 = *(u64 *)(v5 + 48);
    *v6 = v7;
    *(u32 *)((v8 + 260) | 0x8000000000000000LL) |= 0x80000000;
  }
  else
  {
    ((sb_dma_page *)((s64)(regs->m_dma_page)))->write_control(139264);
    if ( v13 != 0 )
    {
      v26 = dma_offset + regs->m_dma_sb_addr;
      v27 = 0;
      if ( v26 < 0 )
        v27 = (unsigned int)v26 - *(u64 *)(regs->m_bridge + 136) + 0x500000000LL;
      ((sb_reg_block *)((s64)(regs->m_reg_block)))->write16(278546, 0);
      __eieio();
      v28 = 1;
      v29 = 0x200000000LL;
    }
    else
    {
      v29 = 0;
      if ( (int)(dma_offset + regs->m_dma_sb_addr) < 0 )
        v29 = dma_offset + regs->m_dma_sb_addr - *(u64 *)(regs->m_bridge + 136) + 0x500000000LL;
      ((sb_reg_block *)((s64)(regs->m_reg_block)))->write16(278546, 12);
      __eieio();
      v28 = 0;
      v27 = 0x200000000LL;
    }
    ((sb_dma_page *)((u64 *)(regs->m_dma_page)))->start((u64)(v29), (s64)(v27), (int)(v14));
    __sync();
    ((sb_dma_page *)((s64)(regs->m_dma_page)))->enable((int)(v28 & 1));
    __eieio();
  }
  return result;
}

int ss2_enable_ss_interrupt(ss2_regs *regs)
{
  unsigned int v;

  ((sb_core *)regs->m_core)->route_irq(0);
  ((sb_core *)regs->m_core)->enable_errors();
  v = (u16)((sb_reg_block *)regs->m_reg_block)->read16(0x4403C);
  ((sb_reg_block *)regs->m_reg_block)->write16(0x4403C, v | 0x100);
  __eieio();
  ((sb_reg_block *)regs->m_reg_block)->write16(0x44010, 15);
  __eieio();
  ((sb_reg_block *)regs->m_reg_block)->write16(0x44012, 15);
  __eieio();
  return ((ioif_device *)regs->m_device)->request_irq((long (*)(void *))&interrupt_handler_ss, (void *)regs->m_state, 46, (ioif_irq **)&regs->m_irq_ss);
}

void ss2_print_number(s64 regs, u64 value, unsigned int width, unsigned int base)
{
  char buf[64];
  if (width > 63)
    width = 63;
  buf[width] = 0;
  for (u64 i = 0; width != 0; i++) {
    u64 x = value;
    for (u64 j = 0; j < i; j++)
      x /= base;
    width--;
    u64 d = x % base;
    buf[width] = d <= 9 ? d + '0' : d + 'a' - 10;
  }
  serial_write(buf, strlen(buf));
}

s64 trans_sb_addr_to_phy_addr(ss2_regs *regs, u64 sb_addr, s64 lpar, u64 *phys, u64 *len)
{
  u64 m_bus_base;
  u64 v10;
  u64 v12;
  s64 v13;
  s64 v15;
  s64 v16;
  u64 v17;
  u64 m_state;
  u64 v19;
  u64 v20;
  u64 v21;
  u64 v22;
  s64 v23;
  u64 v24;
  u64 v25;
  u64 v26;
  s64 v27;
  u64 v29;
  s64 result;
  u64 v31;
  s64 v32;
  s64 v33;
  char v34;
  s64 v35;
  char v36;
  bool v37;
  s64 i;
  unsigned int v39;
  u64 back_chain[14];
  u8 v42[64];

  m_bus_base = regs->m_bus_base;
  v10 = 1LL << regs->m_page_shift;
  if ( m_bus_base > sb_addr || (v12 = sb_addr - m_bus_base, regs->m_lpar != lpar) )
    v12 = 1LL << regs->m_page_shift;
  if ( *(u8 *)(regs->m_state + 2363) == 0 && v12 < v10 )
  {
    *len = v10 - v12;
    goto LABEL_9;
  }
  v13 = (s64)((iosys_device *)regs->m_device)->find_mapped_locked((u64)(sb_addr));
  if ( v13 == 0 )
  {
    (serial_write((const char *)(((u64)"FLASH (SS2) TransSbAddrToPhyAddr search_dma_mapped_bus_region_by_bus_address Fail\n")), 82), 0);
    LODWORD(result) = -13;
    *len = 0;
    *phys = 0;
    return (int)result;
  }
  v15 = *(u64 *)(v13 + 80);
  v16 = *(u64 *)(v13 + 72);
  v17 = ((iosys_device *)regs->m_device)->bus_of((u64)(lpar), (u64)(v15));
  m_state = regs->m_state;
  regs->m_bus_base = v17;
  v19 = *(u64 *)(v16 + 64);
  v20 = sb_addr - v17;
  v21 = v17;
  v22 = 1LL << v19;
  v23 = *(u64 *)(m_state + 328);
  regs->m_page_shift = v19;
  v24 = (1LL << v19) * (v20 / (1LL << v19));
  v25 = v24 + v21;
  v26 = v15 + v24;
  v12 = sb_addr - v25;
  regs->m_bus_base = v25;
  *len = (1LL << v19) - (sb_addr - v25);
  v27 = starship_translate_ea((s64)(v23), (u64)(v26), (u64)(lpar), (u64 *)(&regs->m_phys_base));
  if ( v27 == 0 )
  {
LABEL_8:
    v29 = regs->m_state;
    regs->m_lpar = lpar;
    *(u8 *)(v29 + 2363) = 0;
LABEL_9:
    LODWORD(result) = 0;
    *phys = v12 + regs->m_phys_base;
    return (int)result;
  }
  if ( lpar == 0 )
  {
    regs->m_phys_base = v26;
    *len = v22 - v12 % v22;
    goto LABEL_8;
  }
  (serial_write((const char *)(((u64)"FLASH (SS2) TransSbAddrToPhyAddr get_physical_address Fail 0x:")), 62), 0);
  LOBYTE(v31) = v27;
  v32 = 0;
  v42[16] = 0;
LABEL_16:
  v33 = 16 - v32;
  while ( 1 )
  {
    v34 = v31 & 0xF;
    v35 = (unsigned int)(15 - v32++);
    v36 = (v31 & 0xF) + 48;
    v37 = (v31 & 0xF) <= 9;
    LOBYTE(v31) = v27;
    if ( !v37 )
      v36 = v34 + 87;
    *((u8 *)&back_chain[14] + v35) = v36;
    if ( --v33 == 0 )
      break;
    if ( v32 != 0 )
    {
      v31 = v27;
      for ( i = v32; i != 0; --i )
        v31 >>= 4;
      goto LABEL_16;
    }
  }
  v39 = (s64)strlen((const char *)(v42));
  (serial_write((const char *)(v42), v39), 0);
  (serial_write((const char *)(((u64)"\n")), 1), 0);
  LODWORD(result) = -13;
  *len = 0;
  *phys = 0;
  return (int)result;
}

s64 ss2_ctrl_init(s64 a1)
{
  s64 v2;
  s64 v3;
  s64 v4;
  s64 v5;
  s64 v6;
  s64 v7;
  s64 v8;
  int v10;
  s64 v12;
  int v13;
  char v14;
  s64 v17;
  s64 v18;
  s64 v19;
  u64 v20;
  u64 v21;
  int v22;
  u64 v23;
  char v24;
  bool v25;
  bool v26;
  char v27;
  unsigned int v28;
  s64 v30;
  s64 v31;
  s16 v32;
  s64 v34;
  int v36;
  u32 *v38;
  s64 v39;
  s64 v40;
  s64 v42;
  s64 v43;
  s64 v45;
  int v46;
  u64 v48;
  u64 v49;
  int v50;
  u64 v51;
  char v52;
  bool v53;
  char v54;
  s64 v55;
  s64 v56;
  s64 v57;
  s64 v58;
  int v59;
  int v61;
  u64 v62;
  u64 v63;
  int v64;
  u64 v65;
  char v66;
  bool v67;
  char v68;
  s64 v69;
  s16 v70;
  u64 v71;
  u64 v72;
  int v73;
  u64 v74;
  char v75;
  bool v76;
  char v77;
  u64 v78;
  u64 v79;
  int v80;
  u64 v81;
  char v82;
  bool v83;
  char v84;
  s64 v85;
  u8 v86[8];
  char v87;

  v2 = *(u64 *)(a1 + 8);
  v85 = 0;
  v3 = *(u64 *)(v2 + 160);
  *(u64 *)(a1 + 24) = v3;
  if ( v3 != 0 )
  {
    v55 = *(unsigned int *)(a1 + 136);
    v56 = 0;
    *(u32 *)(a1 + 112) = 0;
    if ( (unsigned int)v55 <= 7 )
      v56 = *(u64 *)(((8 * v55) & 0x7FFFFFFF8LL) + v3 + 72);
    v57 = *(u64 *)(a1 + 24);
    *(u64 *)(a1 + 40) = v56;
    v58 = *(u64 *)(v57 + 24);
    *(u64 *)(a1 + 48) = v58;
    if ( v58 == 0 )
      return -1;
  }
  else
  {
    v4 = *(unsigned int *)(a1 + 136);
    v5 = *(u64 *)(v2 + 168);
    *(u32 *)(a1 + 112) = 1;
    *(u64 *)(a1 + 32) = v5;
    v6 = 0;
    if ( (unsigned int)v4 <= 3 )
      v6 = *(u64 *)(((8 * v4) & 0x7FFFFFFF8LL) + v5 + 56);
    *(u64 *)(a1 + 40) = v6;
  }
  v7 = (s64)((ioif *)((s64)(v2)))->device((s64)(*(unsigned int *)(a1 + 16)));
  v8 = *(u64 *)(a1 + 72);
  *(u64 *)(a1 + 56) = v7;
  if ( (u64)(*(u64 *)(v8 + 128) - 256LL) <= 0xFF )
  {
    if ( (unsigned int)nor_flash_identify((nor_dev *)(*(nor_dev **)(v8 + 312)), (u32 *)((*(u64 *)(v8 + 312) + 28LL))) == 0 )
    {
      v17 = *(u64 *)(a1 + 72);
      v18 = *(u64 *)(a1 + 56);
      v19 = ((u64)&ss2_nor_interrupt);
      *(u32 *)(v17 + 2440) = 2;
      v10 = ((ioif_device *)((s64)(v18)))->request_irq((long (*)(void *))((s64)(v19)), (void *)((s64)(v17)), 50, (ioif_irq **)((s64 *)((a1 + 168))));
      if ( v10 >= 0 )
        goto LABEL_10;
LABEL_14:
      (serial_write((const char *)(((u64)"create interrupt handle error : ")), 32), 0);
      v20 = v10;
      v21 = 0;
      v22 = 8;
      v23 = 0;
      v87 = 0;
      do
      {
        while ( 1 )
        {
          v24 = v20 & 0xF;
          v25 = (v20 & 0xF) > 9;
          v26 = v21++ < v23;
          if ( !v26 )
            break;
          v20 >>= 4;
        }
        --v22;
        ++v23;
        v20 = v10;
        v21 = 0;
        v27 = v24 + 48;
        if ( v25 )
          v27 = v24 + 87;
        v86[v22] = v27;
      }
      while ( v22 != 0 );
      v28 = (s64)strlen((const char *)(v86));
      goto LABEL_20;
    }
  }
  else
  {
    ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->write16(278544, 15);
    __eieio();
    ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->write16(278546, 255);
    __eieio();
  }
  if ( (((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->read16(278550) & 0xFF00) == 0x5E00 )
  {
    v69 = *(u64 *)(a1 + 32);
    *(u32 *)(*(u64 *)(a1 + 72) + 2440LL) = 3;
    ((sb_core *)((s64)(v69)))->route_irq(0);
    ((sb_core *)((s64)(*(u64 *)(a1 + 32))))->enable_errors();
    ss2_select_flash((ss2_regs *)((starship_state *)a1), 2, 2);
    v70 = ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->read16(278588);
    ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->write16(278588, (s16)(v70 | 0x100));
    __eieio();
    ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->write16(278544, 15);
    __eieio();
    ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->write16(278546, 15);
    __eieio();
  }
  v10 = ((ioif_device *)((s64)(*(u64 *)(a1 + 56))))->request_irq((long (*)(void *))((s64)(((u64)&ss2_nor_interrupt))), (void *)((s64)(*(u64 *)(a1 + 72))), 50, (ioif_irq **)((s64 *)((a1 + 168))));
  if ( v10 < 0 )
    goto LABEL_14;
LABEL_10:
  v12 = *(u64 *)(a1 + 56);
  v85 = 0;
  v13 = ((iosys_device *)v12)->map_reserved(0x20000, (u64 *)&v85, (iosys_mapped_region **)(a1 + 64), 12, 0xE000000000000000LL);
  v14 = v13;
  if ( v13 != 0 )
    return -1;
  v30 = *(u64 *)(a1 + 56);
  v31 = v85;
  *(u64 *)(a1 + 120) = v85;
  *(u32 *)(a1 + 128) = ((iosys_device *)v30)->bus_address((u64)(v31));
  v32 = ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->read16(278544);
  ((sb_reg_block *)((s64)(*(u64 *)(a1 + 40))))->write16(278544, (s16)(v32));
  __eieio();
  if ( *(u32 *)(a1 + 112) != 0 )
  {
    v34 = *(u64 *)(a1 + 72);
    if ( *(u32 *)(v34 + 2440) == 3 )
    {
      v46 = ((ioif_device *)((s64)(*(u64 *)(a1 + 56))))->request_irq((long (*)(void *))((s64)(((u64)&interrupt_handler_ss))), (void *)((s64)(v34)), 46, (ioif_irq **)((s64 *)((a1 + 152))));
      if ( v46 < 0 )
      {
        (serial_write((const char *)(((u64)"create interrupt handle error : ")), 32), 0);
        v48 = 0;
        v49 = v46;
        v50 = 8;
        v51 = 0;
        v87 = v14;
        do
        {
          while ( 1 )
          {
            v52 = v49 & 0xF;
            v53 = (v49 & 0xF) > 9;
            v26 = v48++ < v51;
            if ( !v26 )
              break;
            v49 >>= 4;
          }
          --v50;
          ++v51;
          v49 = v46;
          v48 = 0;
          v54 = v52 + 48;
          if ( v53 )
            v54 = v52 + 87;
          v86[v50] = v54;
        }
        while ( v50 != 0 );
LABEL_64:
        v28 = (s64)strlen((const char *)(v86));
LABEL_20:
        (serial_write((const char *)(v86), v28), 0);
        (serial_write((const char *)(((u64)"\n")), 1), 0);
        return -1;
      }
    }
    ((sb_core *)((s64)(*(u64 *)(a1 + 32))))->start();
    v36 = ((ioif_device *)((s64)(*(u64 *)(a1 + 56))))->request_irq((long (*)(void *))((s64)(((u64)&interrupt_handler_ebus))), (void *)((s64)(*(u64 *)(a1 + 72))), 41, (ioif_irq **)((s64 *)((a1 + 176))));
    if ( v36 < 0 )
    {
      (serial_write((const char *)(((u64)"create interrupt handle error : ")), 32), 0);
      v78 = v36;
      v79 = 0;
      v80 = 8;
      v81 = 0;
      v87 = 0;
      do
      {
        while ( 1 )
        {
          v82 = v78 & 0xF;
          v83 = (v78 & 0xF) > 9;
          v26 = v79++ < v81;
          if ( !v26 )
            break;
          v78 >>= 4;
        }
        --v80;
        ++v81;
        v78 = v36;
        v79 = 0;
        v84 = v82 + 48;
        if ( v83 )
          v84 = v82 + 87;
        v86[v80] = v84;
      }
      while ( v80 != 0 );
      goto LABEL_64;
    }
    v38 = (u32 *)((*(u64 *)(*(u64 *)(*(u64 *)(a1 + 32) + 32LL) + 48LL) + 4LL) | 0x8000000000000000LL);
    *v38 |= 2u;
  }
  else
  {
    v59 = ((ioif_device *)((s64)(*(u64 *)(a1 + 56))))->request_irq((long (*)(void *))((s64)(((u64)&interrupt_handler_ss))), (void *)((s64)(*(u64 *)(a1 + 72))), 48, (ioif_irq **)((s64 *)((a1 + 152))));
    if ( v59 < 0 )
    {
      (serial_write((const char *)(((u64)"create interrupt handle error : ")), 32), 0);
      v71 = 0;
      v72 = v59;
      v73 = 8;
      v74 = 0;
      v87 = 0;
      do
      {
        while ( 1 )
        {
          v75 = v72 & 0xF;
          v76 = (v72 & 0xF) > 9;
          v26 = v71++ < v74;
          if ( !v26 )
            break;
          v72 >>= 4;
        }
        --v73;
        ++v74;
        v72 = v59;
        v71 = 0;
        v77 = v75 + 48;
        if ( v76 )
          v77 = v75 + 87;
        v86[v73] = v77;
      }
      while ( v73 != 0 );
      goto LABEL_64;
    }
    v61 = ((ioif_device *)((s64)(*(u64 *)(a1 + 56))))->request_irq((long (*)(void *))((s64)(((u64)&interrupt_handler_dma))), (void *)((s64)(*(u64 *)(a1 + 72))), 40, (ioif_irq **)((s64 *)((a1 + 160))));
    if ( v61 < 0 )
    {
      (serial_write((const char *)(((u64)"create interrupt dma handle error : ")), 36), 0);
      v62 = 0;
      v63 = v61;
      v64 = 8;
      v65 = 0;
      v87 = 0;
      do
      {
        while ( 1 )
        {
          v66 = v63 & 0xF;
          v67 = (v63 & 0xF) > 9;
          v26 = v62++ < v65;
          if ( !v26 )
            break;
          v63 >>= 4;
        }
        --v64;
        ++v65;
        v63 = v61;
        v62 = 0;
        v68 = v66 + 48;
        if ( v67 )
          v68 = v66 + 87;
        v86[v64] = v68;
      }
      while ( v64 != 0 );
      goto LABEL_64;
    }
  }
  v39 = ((u64)(&std::nothrow));
  v40 = (s64)operator new((unsigned long)(40), std::nothrow);
  v42 = v40;
  if ( v40 != 0 )
    (sw_timer_init((void *)(v40), 0, (void (*)())(((u64)&ss2_timeout)), (void *)(*(u64 *)(a1 + 72))), 0);
  *(u64 *)(a1 + 80) = v42;
  v43 = (s64)operator new((unsigned long)(40), std::nothrow);
  v45 = v43;
  if ( v43 != 0 )
    (sw_timer_init((void *)(v43), 0, (void (*)())(((u64)&ss2_nor_timeout)), (void *)(*(u64 *)(a1 + 72))), 0);
  *(u64 *)(a1 + 96) = v45;
  return 0;
}
