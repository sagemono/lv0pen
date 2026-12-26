#ifndef LV1_SPU_MANAGER_H
#define LV1_SPU_MANAGER_H

typedef unsigned long u64;

class spin_lock_guard {
public:
    void release();
    void acquire();
    volatile unsigned int word;
};

class spu_manager {
public:
    int check_spu_idle(long spu_id);
    int restart(unsigned long spu_id);
    int is_running(unsigned long spu_id, bool *running);
    int is_stopped(unsigned long spu_id, bool *stopped);
    int send_loader_params(unsigned long spu_id);
    int start_loader(unsigned long spu_id, unsigned int id);
    int load_lv2ldr_mode4(unsigned long spu_id, long arg0);
    int load_lv2ldr(unsigned long spu_id, long arg0, long arg1, long arg2);
    int load_isoldr(unsigned long spu_id, long arg0, long arg1, long arg2, long arg3,
                    long arg4, long arg5, long arg6);
    int load_appldr(unsigned long spu_id, long arg0, long arg1);
    int run(unsigned long spu_id);
    int handle_class2_interrupt(unsigned long spu_id, u64 status, u64 *clear,
                                u64 *a, u64 *b);
    int handle_class0_interrupt(unsigned long spu_id, u64 status, u64 *clear,
                                u64 *a, u64 *b);
    int exit_isolation(unsigned long spu_id);

    spin_lock_guard lock;
};
extern spu_manager *g_spu_manager;

#endif
