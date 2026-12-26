#ifndef LV1_UX_PTHREAD_H
#define LV1_UX_PTHREAD_H

#include "cellos_core.h"
#include "ux_process.h"
#include "message_queue.h"

int ux_lowest_bit(u64 x);

struct pthread_regs {
    u64 srr0, srr1;
    u64 gpr[32];
    u64 lr, ctr;
    u32 cr, xer;
    u64 m_296[33];
    u32 exception;
    u32 dsisr;
    u64 dar;
};

enum { PTHREAD_KERNEL = 0, PTHREAD_USER = 1 };

class PThread : public Thread {
public:
    PThread(u32 kind, u64 stack_pages, PThread *parent);
    virtual ~PThread();
    virtual void on_event7();
    virtual void vfn8();
    virtual void on_exception(int cause, u64 info);
    virtual void on_event10();
    virtual void on_event11();
    virtual void on_event12();

    int init();
    void clear_signal(int sig);
    bool signal_pending(int sig);
    void set_entry(u64 entry, u64 arg);
    void wake(int status);
    void stack_trace();
    void start();
    static PThread *next_dead();
    static PThread *create(u64 stack_pages, PThread *parent, u32 kind);
    bool attach(AddressProtectionDomain *apd);
    static void on_start(Thread *t);
    static void exit(int code);
    void send_signal(int sig);
    int pending();
    int sleep(void *on, int interruptible);
    void sigreturn();
    void deliver_signals();
    static void on_exit(Thread *t);

    int first_signal()
    {
        if ((m_pending[0] >> (9 - 1)) & 1)
            return 9;
        for (int i = 0; i < 3; i++)
            if (m_pending[i] != 0)
                return ux_lowest_bit(m_pending[i]) + i * 64 + 1;
        return 0;
    }
    int next_signal()
    {
        if (m_pending[0] & (1UL << (9 - 1)))
            return 9;
        for (int i = 0; i < 3; i++)
            if (m_pending[i] != 0)
                return ux_lowest_bit(m_pending[i]) + i * 64 + 1;
        return 0;
    }

    ThreadConfig m_config;
    int m_status;
    Process *m_process;
    u64 m_kstack;
    u64 m_kstack_pages;
    u64 m_user_stack;
    u64 m_sigmask[3];
    u64 m_pending[3];
    u64 m_run_start;
    RelayPoint m_relay;
    ConditionVariable m_cv;
    Context m_kcontext;
    u64 m_saved[70];
    u8 m_in_signal;
    u8 m_has_saved;
    void *m_wait_on;
    int m_wake_status;
    u8 m_detached;
};

extern MessageQueue g_dead_threads;
extern u32 g_kernel_thread_slot;
extern u32 g_user_thread_slot;
extern Mutex g_ux_lock;

#endif
