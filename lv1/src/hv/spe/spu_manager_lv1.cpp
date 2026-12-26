#include "ux_runtime.h"
#include "spu_manager.h"

enum spu_slot_state {
    SPU_SLOT_IDLE = 0,
    SPU_SLOT_LOADING = 1,
    SPU_SLOT_RUNNING = 2,
    SPU_SLOT_LOADED = 3,
    SPU_SLOT_STOPPED = 4,
    SPU_SLOT_EXITING = 5,
    SPU_SLOT_PARAMS_SENT = 6
};

enum { COMPONENT_LV2LDR = 2, COMPONENT_APPLDR = 3, COMPONENT_ISOLDR = 4 };

struct spu_loader_params {
    long args[9];
    long type;
    long args_93[8];
};
struct spu_slot {
    spu_loader_params params;
};

unsigned int spuctl_get_status(long spu_id);
void spuctl_run_request(long spu_id);
void spuctl_clear_sr1_relocate(long spu_id);
void spuctl_set_master_run_control(long spu_id);
void save_spu_slot_sr1(long spu_id);
unsigned int get_spu_slot_state(long spu_id);
spu_slot *get_spu_slot(long spu_id);
int change_spu_slot_state(long spu_id, spu_slot_state new_state);

int spu_manager::restart(unsigned long spu_id)
{
    if (__builtin_expect(get_spu_slot_state(spu_id) != SPU_SLOT_PARAMS_SENT, 1)
        || !(spuctl_get_status(spu_id) & 0x80))
        return -30;
    spuctl_run_request(spu_id);
    return 0;
}

int spu_manager::is_running(unsigned long spu_id, bool *running)
{
    lock.acquire();
    if (spu_id > 7) {
        lock.release();
        return -3;
    }
    unsigned int state = get_spu_slot_state(spu_id);
    if (state == SPU_SLOT_LOADING || state == SPU_SLOT_PARAMS_SENT)
        *running = 1;
    else
        *running = 0;
    lock.release();
    return 0;
}

int spu_manager::is_stopped(unsigned long spu_id, bool *stopped)
{
    lock.acquire();
    if (spu_id > 7) {
        lock.release();
        return -3;
    }
    unsigned int state = get_spu_slot_state(spu_id);
    if (state == SPU_SLOT_RUNNING || state == SPU_SLOT_STOPPED)
        *stopped = 1;
    else
        *stopped = 0;
    lock.release();
    return 0;
}

int spu_manager::load_lv2ldr_mode4(unsigned long spu_id, long arg0)
{
    lock.acquire();
    int rc = check_spu_idle(spu_id);
    if (rc != 0)
        goto out;
    {
        spu_slot *slot = get_spu_slot(spu_id);
        slot->params.args[0] = arg0;
        slot->params.args[1] = 0;
        slot->params.args[2] = 0;
        slot->params.args[3] = 0;
        slot->params.type = 4;
        rc = start_loader(spu_id, COMPONENT_LV2LDR);
        if (rc != 0) {
            lock.release();
            return -99;
        }
    }
    lock.release();
    return 0;
out:
    lock.release();
    return rc;
}

int spu_manager::load_lv2ldr(unsigned long spu_id, long arg0, long arg1, long arg2)
{
    lock.acquire();
    int rc = check_spu_idle(spu_id);
    if (rc != 0)
        goto out;
    {
        spu_slot *slot = get_spu_slot(spu_id);
        slot->params.args[0] = arg0;
        slot->params.args[1] = arg1;
        slot->params.args[2] = arg2;
        slot->params.args[3] = -1;
        slot->params.type = 1;
        rc = start_loader(spu_id, COMPONENT_LV2LDR);
        if (rc != 0) {
            lock.release();
            return -99;
        }
    }
    lock.release();
    return 0;
out:
    lock.release();
    return rc;
}

int spu_manager::load_isoldr(unsigned long spu_id, long arg0, long arg1, long arg2, long arg3,
                             long arg4, long arg5, long arg6)
{
    lock.acquire();
    int rc = check_spu_idle(spu_id);
    if (rc != 0)
        goto out;
    {
        spu_slot *slot = get_spu_slot(spu_id);
        slot->params.args[0] = arg0;
        slot->params.args[1] = arg1;
        slot->params.args[2] = arg2;
        slot->params.args[3] = arg3;
        slot->params.args[4] = arg4;
        slot->params.args[5] = arg5;
        slot->params.args[6] = arg6;
        slot->params.type = 3;
        rc = start_loader(spu_id, COMPONENT_ISOLDR);
        if (rc != 0) {
            lock.release();
            return -99;
        }
    }
    lock.release();
    return 0;
out:
    lock.release();
    return rc;
}

int spu_manager::load_appldr(unsigned long spu_id, long arg0, long arg1)
{
    lock.acquire();
    int rc = -3;
    switch (spu_id) case 0 ... 7: {
        spu_slot *slot = get_spu_slot(spu_id);
        slot->params.args[0] = arg0;
        slot->params.args[1] = arg1;
        slot->params.type = 5;
        rc = -30;
        switch (get_spu_slot_state(spu_id)) {
        case SPU_SLOT_IDLE:
            rc = start_loader(spu_id, COMPONENT_APPLDR);
            break;
        case SPU_SLOT_PARAMS_SENT:
            save_spu_slot_sr1(spu_id);
            spuctl_clear_sr1_relocate(spu_id);
            __asm__ volatile("eieio" ::: "memory");
            rc = send_loader_params(spu_id);
            if (rc == 0)
                rc = restart(spu_id);
            break;
        }
    }
    lock.release();
    return rc;
}

int spu_manager::run(unsigned long spu_id)
{
    lock.acquire();
    if (spu_id > 7) {
        lock.release();
        return -3;
    }
    if (get_spu_slot_state(spu_id) != SPU_SLOT_LOADED) {
        lock.release();
        return -30;
    }
    if (change_spu_slot_state(spu_id, SPU_SLOT_RUNNING) != 0) {
        lock.release();
        return -99;
    }
    spuctl_set_master_run_control(spu_id);
    spuctl_run_request(spu_id);
    lock.release();
    return 0;
}
