#ifndef LV1_IOSYS_SB_FLASH_H
#define LV1_IOSYS_SB_FLASH_H

#include "iosys_raw.h"
#include "iosys_patac.h"

class ss2_regs;
struct ss_cmd;
struct nor_dev;

#ifdef STARSHIP_STATE_FULL
struct starship_buf {
    u64 m_ea;
    u64 m_real;
    u32 m_len;
};
struct starship_slot {
    u32 m_state;
    u32 m_kind;
    u64 m_8;
    u64 m_tag;
    u64 m_lpar;
    union {
        struct {
            u64 m_lsn;
            u32 m_nsec;
            u64 m_ea;
            u32 m_flags;
            u64 m_real;
            u64 m_48;
            u64 m_50;
        } m_rw;
        struct {
            u32 m_cmd;
            starship_buf m_in;
            starship_buf m_out;
        } m_command;
    };
};
enum {
    STARSHIP_SLOT_QUEUED = 0,
    STARSHIP_SLOT_FREE = 1,
    STARSHIP_SLOT_RUNNING = 2,
    STARSHIP_SLOT_ABORTED = 3
};
#endif

class starship : public storage_dma_device {
public:
    char pad_1608[0x1608 - sizeof(storage_dma_device)];
    u32 m_chip_flag;
    u32 m_init_status;
    char m_state[0x8];
    u32 m_err_intreg;
    char pad_161c[0x4];
    u64 m_lsn;
    u32 m_nsec;
    u32 m_flags;
    u64 m_lpar_ea;
    u64 m_ea;
    char pad_1640[0x8];
    u32 m_sb_addr;
    u32 m_done;
    u32 m_chunk;
    u32 m_error;
    u32 m_retries;
    u32 m_scenario;
    u32 m_stage;
    u32 m_1664;
    u32 m_1668;
    char pad_166c[0x4];
    u64 m_on_done;
    u64 m_lpar;
    u64 m_tag;
    u64 m_tb_per_usec;
    u64 m_flash_boot;
    u64 m_running_tag;
    u8 m_running;
    char pad_16a1[0x7];
    u64 m_cmd_regs;
    u64 m_cmd_result;
    u64 m_edec_usr_addr;
    u32 m_edec_usr_offset;
    char pad_16c4[0x4];
    u64 m_edec_usr_lpar;
    u64 m_edec_dsc_addr;
    u32 m_edec_dsc_offset;
    char pad_16dc[0x4];
    u64 m_edec_dsc_lpar;
    u64 m_edec_lbn;
    u32 m_edec_num;
    u32 m_edec_secsize;
    u32 m_edec_key;
    u32 m_edec_enc_or_dec;
    u64 m_edec_done;
    u64 m_edec_done_arg;
    u32 m_edec_result;
    u32 m_edec_kind;
    u32 m_edec_ss_io_count;
    u32 m_edec_64;
    u64 m_edec_ss_sb_addr;
    u32 m_edec_70;
    u32 m_edec_key_slot;
    u32 m_edec_xts;
    char pad_1734[0x4];
    u64 m_regs;
    u64 m_proto;
    u64 m_sp_tp;
    u64 m_cmd;
    u64 m_self;
    u64 m_encdec;
    u64 m_timer;
    u64 m_timer_list;
    u64 m_result_buf;
#ifdef STARSHIP_STATE_FULL
    union {
        char m_queue_area[0x778];
        struct {
            char pad_1780[0x1F8];
            volatile starship_slot m_slots[16];
        };
    };
    volatile u32 m_queue_head;
#else
    char m_queue_area[0x778];
    u32 m_queue_head;
#endif
    char pad_1efc[0x4];
    u32 m_err_status;
    u8 m_corrected;
    char pad_1f05[0x3];
    u32 m_bad_blocks_default;
    u32 m_bad_blocks_after_format;
    u32 m_emmc_error01;
    u32 m_emmc_moni_error2;
    u32 m_emmc_error34;
    char pad_1f1c[0x4];
    u64 m_real_addr;
    u8 m_fw_revision;
    u8 m_fw_revision_1;
    u8 m_fw_revision_2;
    u8 m_fw_revision_3;
    u8 m_fw_revision_4;
    u8 m_fw_revision_5;
    u8 m_fw_revision_6;
    u8 m_fw_revision_7;
    u8 m_1f30;
    u8 m_1f31;
    u8 m_1f32;
    u8 m_1f33;
    u8 m_1f34;
    u8 m_1f35;
    u8 m_1f36;
    u8 m_1f37;
    u8 m_option_info0;
    u8 m_option_info1;
    u8 m_1f3a;
    u8 m_1f3b;
    u8 m_1f3c;
    u8 m_1f3d;
    u8 m_1f3e;
    u8 m_1f3f;
    u8 m_1f40;
    u8 m_1f41;
    u8 m_1f42;
    u8 m_1f43;
    u8 m_1f44;
    u8 m_1f45;
    u8 m_1f46;
    u8 m_1f47;
    u8 m_timer_armed;
    u8 m_nor_timer_armed;
    u8 m_edec_timer_armed;
    u8 m_1f4b;
    u8 m_cmd_a2;
    u8 m_1f4d;
    u8 m_1f4e;
    u8 m_1f4f;
    u8 m_1f50;
    u8 m_1f51;
    u8 m_1f52;
    u8 m_1f53;
    u16 m_cmd_a2_08;
    u8 m_1f56;
    u8 m_1f57;
    u16 m_cmd_a2_dir;
    u8 m_1f5a;
    u8 m_1f5b;
    u32 m_cmd_a2_len;
    u8 m_cmd_a7;
    u8 m_1f61;
    u8 m_1f62;
    u8 m_1f63;
    u8 m_1f64;
    u8 m_1f65;
    u8 m_1f66;
    u8 m_1f67;
    u8 m_1f68;
    u8 m_1f69;
    u8 m_1f6a;
    u8 m_1f6b;
    u16 m_cmd_a7_dir;
    u8 m_1f6e;
    u8 m_1f6f;
    u32 m_cmd_a7_len;
    u8 m_1f74;
    u8 m_1f75;
    u8 m_1f76;
    u8 m_1f77;
    u8 m_1f78;
    u8 m_1f79;
    u8 m_1f7a;
    u8 m_1f7b;
    u16 m_1f7c;
    u8 m_1f7e;
    u8 m_1f7f;
    u16 m_emmc_resp0;
    u16 m_emmc_resp1;
    char pad_1f84[0x10];
    u8 m_more;
    u8 m_edec_pending;
    char pad_1f96[0x2];
    u32 m_flash_type;
    u32 m_lock_owner;
    u8 m_lock_held;
    char pad_1fa1[0x117];
    u32 m_20b8;
    char pad_20bc[0x14];
    u64 m_ioif;
    ss2_regs *m_regs_obj;
    s64 *m_proto_obj;
    nor_dev *m_sp_tp_obj;
    ss_cmd *m_cmd_obj;
    u64 m_encdec_dev;
    char m_timeout_timer[0x28];
    u32 m_intr_lock;
    char pad_212c[0x18];
    u32 m_regs_ok;
    u64 m_type;

    ~starship();
};

struct ss_taskfile {
    u16 m_reg04;
    u16 m_count;
    u16 m_adr_low;
    u16 m_adr_high;
    u16 m_int_enable;
    u16 m_command;
    u16 m_reg18;
    u8 m_protocol;
    u8 m_dir_in;
    u64 m_buffer;
    u32 m_size;
    u16 m_ext;
    u16 m_ext_reg20;
    u16 m_ext_reg22;
    u16 m_ext_reg38;
    u16 m_ext_reg3a;
    u16 m_ext_2e;
};

struct ss_cmd {
    u64 m_proto;
    ss_taskfile m_tf;
    u64 m_30;
};

struct nor_dev {
    u64 m_ss2;
    char pad_8[0x8];
    u64 m_op;
    u8 m_swapped;
    char pad_19[0x3];
    u32 m_chip_type;
};

class ss2_regs;
class iosys_mapped_region;

struct starship_state {
    u64 m_last_intreg;
    u32 m_err_intreg;
#ifdef STARSHIP_STATE_FULL
    char pad_c[0x4];
    u64 m_lsn;
    u32 m_nsec;
    u32 m_flags;
#else
    char pad_c[0xc];
    u64 m_unused_18;
#endif
    u64 m_unused_20;
    u64 m_ea;
    u64 m_unused_30;
#ifdef STARSHIP_STATE_FULL
    u32 m_sb_addr;
    u32 m_done;
    u32 m_chunk;
#else
    u64 m_unused_38;
    char pad_40[0x4];
#endif
    u32 m_error;
#ifdef STARSHIP_STATE_FULL
    u32 m_retries;
    int m_scenario;
    int m_stage;
    char pad_54[0x4];
    u32 m_1668;
    char pad_5c[0x4];
#else
    u64 m_retries_scenario;
    u32 m_stage;
    char pad_54[0xc];
#endif
    u64 m_on_done;
    char pad_68[0x8];
    u32 m_unused_70;
    char pad_74[0x4];
    u64 m_tb_per_usec;
    char pad_80[0x4];
    u32 m_unused_84;
#ifdef STARSHIP_STATE_FULL
    char pad_88[0x10];
    u64 m_cmd_regs;
    char pad_a0[0x8];
    u64 m_edec_usr_addr;
    u32 m_edec_usr_offset;
    char pad_b4[0xc];
    u64 m_edec_dsc_addr;
    u32 m_edec_dsc_offset;
    char pad_cc[0xc];
    u64 m_edec_lbn;
    u32 m_edec_num;
    u32 m_edec_secsize;
    char pad_e8[0x8];
    u64 m_edec_done;
    u64 m_edec_done_arg;
    u32 m_edec_result;
    u32 m_edec_kind;
    u32 m_edec_ss_io_count;
    char pad_10c[0xc];
    u32 m_edec_70;
    char pad_11c[0x4];
    u32 m_edec_xts;
    char pad_124[0x4];
#else
    char pad_88[0x38];
    u64 m_unused_c0;
    u64 m_unused_c8;
    u64 m_unused_d0;
    u64 m_unused_d8;
    char pad_e0[0x48];
#endif
    u64 m_regs;
    u64 m_proto;
    u64 m_sp_tp;
#ifdef STARSHIP_STATE_FULL
    u64 m_cmd;
#else
    char pad_140[0x8];
#endif
    u64 m_self;
#ifdef STARSHIP_STATE_FULL
    u64 m_encdec;
    u64 m_timer;
    u64 m_timer_list;
    char pad_168[0x784];
#else
    char pad_150[0x79c];
#endif
    u32 m_last_status;
    u32 m_err_status;
    u8 m_corrected;
    char pad_8f5[0x3];
    u32 m_bad_blocks_default;
    u32 m_bad_blocks_after_format;
    u32 m_emmc_error01;
    u32 m_emmc_moni_error2;
    u32 m_emmc_error34;
#ifdef STARSHIP_STATE_FULL
    char pad_90c[0x4];
    u64 m_real_addr;
    char pad_918[0x10];
#else
    char pad_90c[0x1c];
#endif
    u8 m_option_info0;
    u8 m_option_info1;
    char pad_92a[0xe];
#ifdef SS2_CTRL_UNIT
    bool m_timer_armed;
    bool m_nor_timer_armed;
#else
    u8 m_timer_armed;
    u8 m_nor_timer_armed;
#endif
#ifdef STARSHIP_STATE_FULL
    bool m_edec_timer_armed;
#else
    char pad_93a[0x1];
#endif
    u8 m_nor_busy;
    char pad_93c[0x34];
    u16 m_emmc_resp0;
    u16 m_emmc_resp1;
    u16 m_emmc_resp2;
    u16 m_emmc_resp3;
    u16 m_emmc_resp4;
    u16 m_emmc_resp5;
    u16 m_emmc_resp6;
    u16 m_emmc_resp7;
    u16 m_emmc_resp8;
    u16 m_emmc_resp9;
    u8 m_more;
#ifdef STARSHIP_STATE_FULL
    u8 m_edec_pending;
    char pad_986[0x2];
#else
    char pad_985[0x3];
#endif
    u32 m_flash_type;
    char pad_98c[0xc];
    u64 m_nor_offset;
    u64 m_nor_length;
    u64 m_nor_dma_addr;
    u64 m_nor_dma_ctx;
    u64 m_nor_pos;
    u64 m_nor_9c0;
    u64 m_nor_9c8;
    u64 m_nor_chip_part;
    u64 m_nor_dma_pos;
    u64 m_nor_left;
    u64 m_nor_chip_pos;
    u64 m_nor_chip_dma_pos;
    u64 m_nor_chip_left;
    u64 m_nor_cur_chip;
    u64 m_nor_sector_part;
    u64 m_nor_chip;
    u64 m_nor_sector;
    u64 m_nor_save;
    u64 m_nor_sector_size;
    u64 m_nor_done;
    u64 m_nor_size;
    u64 m_nor_src;
    u64 m_nor_sector_addr;
    u64 m_nor_addr;
    u32 m_nor_prog_chip;
    char pad_a5c[0x4];
    u16 m_nor_word;
    char pad_a62[0x3e];
    u32 m_nor_op;
    u32 m_nor_stage;
    u32 m_nor_error;
    char pad_aac[0x4];
    u64 m_nor_started_tb;
    u8 m_nor_waiting;
};

struct pciexc {
    u64 m_vptr;
    u64 m_regs_base;
    u64 m_regs_size;
    u64 m_window_size;
    u64 m_dma_window_size;
    u8 m_started;
    char pad_29[0x7];
    u64 m_device;
    u64 m_ioif;
    u32 m_chip;
    char pad_44[0x4];
    u64 m_cfg_regs;
    u64 m_ctl;
    u64 m_memory;
    char m_maps[0x100];
    u32 m_lock;
};

s64 starship__init_status(starship *ship);
s64 starship_translate_ea(s64 a1, u64 a2, u64 a3, u64 *a4);
s64 starship__construct(starship *ship, s64 a2, s64 a3, s64 a4, s64 a5);
s64 starship__on_complete(s64 result, starship *ship, int err);
void starship__intr_exec(s64 unused, starship *ship);
s64 ss_cmd_issue_ext(ss_cmd *cmd, s64 buf, s64 taskfile);
s64 ss_cmd_issue(ss_cmd *cmd, s64 buf, s64 taskfile);
s64 ss_cmd_51(ss_cmd *cmd);
s64 ss_cmd_erase(ss_cmd *cmd, u64 lsn, s16 nsec);
s64 ss_cmd_0c(ss_cmd *cmd, s16 count);
s64 ss_cmd_840c(ss_cmd *cmd);
s64 ss_cmd_840d(ss_cmd *cmd);
s64 ss_cmd_8d19(ss_cmd *cmd, s64 buf, u64 lsn, int nsec);
s64 ss_cmd_8417(ss_cmd *cmd, s16 a2, bool bit15);
s64 ss_cmd_identify(ss_cmd *cmd, s64 buf);
s64 ss_cmd_write_dma(ss_cmd *cmd, s64 buf, u64 lsn, int nsec);
s64 ss_cmd_read_dma(ss_cmd *cmd, s64 buf, u64 lsn, int nsec);
void ss_get_result(s64 *proto, u16 *out);
int sw_reset_ptcl(s64 *proto);
s64 ss2_hw_reset(s64 *proto);
int ss_transfer(s64 *proto, ss_taskfile *tf, unsigned int more);
s64 ss_operation(s64 *proto, ss_taskfile *tf, u64 *unused);
int nor_flash_get_size(nor_dev *nor, u64 *size);
s64 nor_flash_chip_count(nor_dev *nor);
int nor_flash_bus_timing(nor_dev *nor);
int nor_flash_identify(nor_dev *nor, u32 *type);
s64 nor_flash_program(nor_dev *nor, s64 offset, s64 size, s64 dma_addr, s64 dma_ctx);
s64 nor_flash_erase(nor_dev *nor, s64 offset, s64 size, s64 dma_addr, s64 dma_ctx);
s64 nor_flash_continue(s64 a1, starship_state *op);
s64 nor_flash_write(nor_dev *nor, s64 offset, s64 size, s64 dma_addr, s64 dma_ctx);
void ss2_regs_write_data(s64 *regs, u8 *buf, unsigned int size);
void ss2_regs_read_data(s64 *regs, u64 buf, unsigned int size);
void ss2_regs_issue_command(s64 *regs, u16 command);
void ss2_regs_write_taskfile(s64 *regs, u16 *tf);
void ss2_regs_read_taskfile(s64 *regs, u16 *tf);
s64 ss2_regs_set_dma_size(s64 regs, s64 unused, unsigned int value);
u32 ss2_regs_chip_id(s64 regs);
s64 ss2_regs_io_base(s64 regs);
s64 ss2_regs_buffer_io_base(s64 regs);
u16 ss2_regs_read_44042(s64 regs);
u16 ss2_regs_read_44040(s64 regs);
u16 ss2_regs_read16(s64 regs, s64 off);
u16 ss2_regs_read_44016(s64 regs);
u16 ss2_regs_read_44014(s64 regs);
u16 ss2_regs_read_44010(s64 regs);
u16 ss2_regs_read_4400e(s64 regs);
void ss2_regs_write16(s64 regs, s64 off, u16 v);
void ss2_regs_write_44014(s64 regs, u16 v);
void ss2_regs_write_44012(s64 regs, u16 v);
void ss2_regs_write_44010(s64 regs, u16 v);
u64 ss2_regs_address(s64 regs);
void ss2_regs_puts(s64 regs, const char *s);
void ss2_arm_timeout(ss2_regs *regs, u64 usec);
void ss2_rearm_nor_timeout(ss2_regs *regs, u64 usec);
#ifdef DMA_BUFF_MAP_INT
int dma_buff_map(s64 regs, s64 ea, s64 lpar, u64 size, s64 *sb_addr);
#else
s64 dma_buff_map(s64 regs, s64 ea, s64 lpar, u64 size, s64 *sb_addr);
#endif
void ss2_select_flash(ss2_regs *regs, int mode, int chip);
s64 ss2_interrupt_status(s64 result, starship_state *st);
s64 kick_dma(ss2_regs *regs, u8 dma_dir, unsigned int dma_offset, unsigned int dma_size, unsigned int more);
int ss2_enable_ss_interrupt(ss2_regs *regs);
void ss2_print_number(s64 regs, u64 value, unsigned int width, unsigned int base);
s64 trans_sb_addr_to_phy_addr(ss2_regs *regs, u64 sb_addr, s64 lpar, u64 *phys, u64 *len);
s64 ss2_ctrl_init(s64 a1);
s64 sub_2887C0(s64 a1);

class ss2_regs {
public:
    u64 m_ioif;
    u32 m_device_index;
    char pad_14[0x4];
    u64 m_bridge;
    u64 m_core;
    u64 m_reg_block;
    u64 m_dma_page;
    u64 m_device;
    iosys_mapped_region *m_reserved;
    u64 m_state;
    u64 m_timer;
    void *m_timer_list;
    u64 m_nor_timer;
    void *m_nor_timer_list;
    u32 m_use_core;
    char pad_74[0x4];
    u64 m_buffer;
    u32 m_buffer_bus;
    u32 m_dma_sb_addr;
    u32 m_index;
    char pad_8c[0xc];
    u64 m_irq_ss;
    u64 m_irq_dma;
    u64 m_irq_nor;
    char pad_b0[0x10];
    u64 m_page_shift;
    u64 m_bus_base;
    u64 m_phys_base;
    u64 m_lpar;

    ss2_regs(s64 io, int device_index, int block_index, s64 owner);
    virtual ~ss2_regs();
};

#endif
