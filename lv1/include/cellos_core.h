#ifndef LV1_CELLOS_CORE_H
#define LV1_CELLOS_CORE_H

#include "ux_runtime.h"
#include "cellos_std.h"

template <class T> class ptr32 {
public:
    u32 m_value;

    operator T *() const { return (T *)(u64)m_value; }
    T *operator->() const { return (T *)(u64)m_value; }
    ptr32 &operator=(T *p)
    {
        m_value = (u32)(u64)p;
        return *this;
    }
};

class CoreLink {
public:
    bool empty() { return m_next == this; }
#ifdef CORE_LINK_CTOR
    CoreLink() { m_prev = this; m_next = this; }
#endif
#ifdef CORE_WAIT_UNIT
    void unlink()
    {
        CoreLink *prev = m_prev;
        CoreLink *next = m_next;
        prev->m_next = next;
        next->m_prev = prev;
    }
#endif

    CoreLink *m_prev;
    CoreLink *m_next;
};

struct fatal_info {
    const char *message;
    const void *object;
};

class Thread;

class AddressProtectionDomain;
struct ThreadConfig;

enum terminate_result {
    TERMINATE_OK = 0,
    TERMINATE_LOCKED = 7
};

class Context {
public:
    typedef void (*resume_fn)(class ThreadContext *tc);
    void reset(int kind);
    ~Context();
    Context() { reset(0); }
    explicit Context(int kind) { reset(kind); }
    int kind();

    resume_fn m_resume;
    u64 m_regs[72];
    u8 m_in_use;
};

class ThreadContext {
public:
    ThreadContext();
    virtual ~ThreadContext();
    virtual enum terminate_result _terminate();

    u8 first_run();
    Context *context();
    Context *active_context();
    bool has_override();
    void resume();
    void activate_domain(AddressProtectionDomain *apd);
    Context *set_override(Context *c);
#ifdef CORE_THREAD_CONTEXT_UNIT
    enum error {
        CONTEXT_OK = 0,
        CONTEXT_INVALID = 9,
        CONTEXT_UNSUPPORTED = 22,
        CONTEXT_ERROR_MAX = 31
    };
    error apply(ThreadConfig *cfg);
#else
    int apply(ThreadConfig *cfg);
#endif

    u64 m_8, m_16, m_24;
    char m_pad32[44 - 32];
    u32 m_ctx_flags;
    Context m_context;
    Context *m_current;
    Context *m_override;
    Context *m_saved;
    u64 m_664;
    u32 m_wait_reason;
    u32 m_676;
    union {
        void (*m_on_exit)(Thread *t);
        struct {
            u32 m_680;
            int m_priority;
        };
    };
    void (*m_on_start)(Thread *t);
    u8 m_first_run;
    u8 m_dispatchable;
    u32 m_pending;
};

class HandlerBase;

struct core_hooks {
    ThreadContext *(*on_fatal)(ThreadContext *ctx, long cause, const void *info);
    u64 m_8;
    u64 (*on_interrupt)(HandlerBase *h);
    u64 m_24[4];
    u32 m_ceiling;
    u32 m_60;
    u64 m_64;
    HandlerBase **m_handlers;
    ThreadContext *current;
    u64 m_88;
    u32 m_96;
    u32 m_max_priority;
    char m_active[40];
    u32 m_144;
    u32 m_base_priority;
};
extern core_hooks g_core_hooks;

ThreadContext *current_context();

void raise_fatal(ThreadContext *ctx, int cause, const void *info);

class Deferred;

class Scheduler {
public:
    static u8 lock();
    void unlock();
    void enqueue(Thread *t, int tail);
    void dequeue(Thread *t);
    int defer(Deferred *d);
    Thread *top();

    Deferred *m_head;
    Deferred *m_tail;
    CoreLink *m_queues;
    u32 *m_bitmap;
    u32 m_summary;
    u32 m_levels;
    u32 m_base;
    u8 m_locked;
};

u32 nucleus_lock();
void nucleus_unlock(u32 state);

void core_assert(const char *file, int line, const char *fmt, ...);
extern Scheduler g_scheduler;
class Thread;
Thread *last_thread();
void scheduler_requeue(Thread *t);

u8 set_dispatchable(u8 on);

class ThreadBase : public CoreLink {
public:
#ifdef CORE_THREAD_CTORS
    ThreadBase()
    {
        CoreLink *l = this;
        l->m_prev = l;
        l->m_next = l;
    }
#endif
    virtual ~ThreadBase();
};

class ConditionVariable;
class Waiter;
class Waitable;

class InheritHead {
public:
    virtual ~InheritHead() { }
};

class WeakRecord : public CoreLink {
public:
    Thread *m_thread;
    u32 m_status;
    u8 m_counted;
};

class InheritRecord : public InheritHead, public CoreLink {
public:
    virtual ~InheritRecord() { }
#ifdef CORE_WAIT_UNIT
    InheritRecord(Thread *t, u64 key);
#endif
    Thread *m_thread;
    Thread *m_owner;
    u64 m_key;
};

enum core_result {
    CORE_OK = 0,
    CORE_PENDING = 1,
    CORE_MISUSED = 17,
    CORE_RESULT_MAX = 31
};

enum thread_request {
    THREAD_RUN = 0,
    THREAD_TERMINATE = 1,
    THREAD_STOP = 2
};

class Thread : public ThreadBase, public ThreadContext {
public:
    virtual ~Thread();
    virtual void block(Waitable *on, Waiter *w, u8 flag);
    virtual void unblock(Waiter *w);
    virtual Thread *self();
    virtual core_result start(class RelayPoint *rp);
    virtual terminate_result _terminate();
    virtual void on_event7();
    virtual void vfn8();
    virtual void on_exception(int cause, u64 info);
    virtual void on_event10();
    virtual void on_event11();
    virtual void on_event12();

    static thread_request state();
    void set_wait_reason(u32 reason);
    u32 is_strict();
    u32 wait_reason();
    core_result configure(struct ThreadConfig *cfg);
    Thread(const char *name, u8 user);
    void set_exception(int code, u64 info);
    int setBasePriority(int prio, core_status *st);
    u32 lock_count();
    u32 add_lock();
    void release_lock();
    void remove_inheritance(InheritRecord *r);
    void update_inheritance(InheritRecord *r);
    void inherit(InheritRecord *r);
    void terminate_self();
    class WeakLock *set_weak(class WeakLock *w);
    void clear_weak();
    void (*set_on_exit(void (*fn)(Thread *)))(Thread *);
    void (*set_on_start(void (*fn)(Thread *)))(Thread *);
    u32 set_flags(u32 bits);
    AddressProtectionDomain *set_domain(AddressProtectionDomain *apd);
    core_result terminate();
    static u8 set_dispatchable(u8 on);
    void raise_ceiling(int prio);
    void drop_ceiling();
    inline void recompute(int cur);
    inline void set_run_priority(int prio);

    u32 m_base_priority;
    int m_run_priority;
    int m_ceiling;
    Waitable *m_waiting_on;
    Waiter *m_waiter;
    u8 m_wait_flag;
    WeakRecord m_weak_record;
    u32 m_ceilings;
    u32 m_flags;
    class RelayPoint *m_relay;
    CoreLink m_inherited;
    class WeakLock *m_weak;
    u32 m_strict;
    int m_exception;
    u64 m_exception_info;
    u32 m_user;
    u32 m_860;
    u32 m_lock_count;
    u32 m_868;
};

struct ThreadConfig {
    void (*entry)(void *);
    void *arg;
    u32 m_16;
    u32 m_20;
    u64 m_24, m_32, m_40;
    u32 m_48, m_52;
    u64 m_56, m_64;
#ifdef CORE_THREAD_CONFIG_BOOL
    bool m_72, m_73, m_74, m_75;
#else
    u8 m_72, m_73, m_74, m_75;
#endif
};

static inline Thread *current_thread()
{
    return static_cast<Thread *>(current_context());
}

#define CORE_FATAL_WHILE(cond, reason, msg, obj)                        \
    do {                                                                \
        if (cond) {                                                     \
            fatal_info info_ = { msg, obj };                            \
            current_thread()->set_wait_reason(reason);                  \
            do                                                          \
                raise_fatal(current_context(), 4, &info_);              \
            while (cond);                                               \
        }                                                               \
    } while (0)

#define CORE_MISUSE(reason, msg)                                        \
    do {                                                                \
        Thread *t_ = current_thread();                                  \
        t_->set_wait_reason(reason);                                    \
        if (t_->is_strict())                                            \
            raise_fatal(current_context(), 3, msg);                     \
    } while (0)

class TimerEvent : public CoreLink {
public:
    TimerEvent();
    virtual ~TimerEvent();
    virtual void arm();
    virtual void disarm();
    virtual void fire() = 0;
    void set_time(u64 t);

    u64 m_time;
#ifdef CORE_TIMER_FLAG_BOOL
    bool m_armed;
#else
    u8 m_armed;
#endif
};

class TimerQueue {
public:
    static TimerQueue *instance();
    void add(TimerEvent *e);
    void expire();
    void remove(TimerEvent *e);

    CoreLink m_events;
#ifdef CORE_TIMER_FLAG_BOOL
    bool m_busy;
#else
    u8 m_busy;
#endif
};

#ifndef LV1_CELLOS_CORE_WAIT
#define LV1_CELLOS_CORE_WAIT
class Waitable {
public:
    virtual ~Waitable() { }
    virtual void reorder(Waiter *w) = 0;
    virtual void wakeup(Waiter *w, u32 status) = 0;
};

class WeakLock : public Waitable {
public:
    virtual ~WeakLock();
    virtual void reorder(Waiter *w);
    virtual void wakeup(Waiter *w, u32 status);
    u32 try_lock(CoreLink *link);
    void release(Thread *t, int keep);

    CoreLink m_waiters;
    Thread *m_holder;
};

class WaitQueue : public Waitable {
public:
    WaitQueue(u32 kind);
    virtual ~WaitQueue() { }
    virtual void reorder(Waiter *w);
    virtual void enqueue(Waiter *w);
    virtual void remove(Waiter *w);
    Waiter *first();

    CoreLink m_waiters;
    u32 m_kind;
    u32 m_count;
};

class Waiter : public CoreLink {
public:
    Waiter(Thread *t, u64 arg);
    virtual ~Waiter();
    virtual Waitable *queue() = 0;
    virtual void cancel(u32 status) = 0;
    void wake(u32 status);

    Thread *m_thread;
    u32 m_status;
    u64 m_arg;
};

class MutexWaiter : public Waiter {
public:
    MutexWaiter(Thread *t, class Mutex *m, u64 arg);
    virtual ~MutexWaiter();
    virtual Waitable *queue();
    virtual void cancel(u32 status);

    class Mutex *m_mutex;
    InheritRecord m_inherit;
};

class CvWaiter : public Waiter {
public:
    CvWaiter(Thread *t, ConditionVariable *cv, u64 arg);
    virtual ~CvWaiter() { }
    virtual Waitable *queue();
    virtual void cancel(u32 status);

    ConditionVariable *m_cv;
};

class WaiterTimeout : public TimerEvent {
public:
    virtual ~WaiterTimeout() { }
    virtual void fire();

    Waiter *m_waiter;
};

class TimedWaiter : public Waiter {
public:
    TimedWaiter(Thread *t, Waitable *q, u64 arg);
    virtual ~TimedWaiter();
    virtual Waitable *queue();
    virtual void cancel(u32 status);

    WaiterTimeout m_timeout;
    Waitable *m_queue;
};

class TimerWaiter : public Waiter {
public:
    TimerWaiter(Thread *t, class Timer *tm, u64 arg);
    virtual ~TimerWaiter() { }
    virtual Waitable *queue();
    virtual void cancel(u32 status);

    class Timer *m_timer;
    u64 m_time;
};

class Timer : public WaitQueue, public TimerEvent {
public:
    Timer();
    virtual ~Timer();
    virtual void wakeup(Waiter *w, u32 status);
    virtual void fire();
    u64 cancel();
    u32 wait(u64 time);

    u64 m_period;
    bool m_periodic;
};

class RelayPoint : public WaitQueue {
public:
    RelayPoint();
    virtual ~RelayPoint();
    virtual void wakeup(Waiter *w, u32 status);

    void start();
    void terminate();
    bool pending();
    u32 wait(Thread *t, Waiter *w);
    u32 wait();

    u64 m_started : 1;
    u64 m_terminated : 1;
    u64 m_rest : 62;
};

class ConditionVariable : public WaitQueue {
public:
    ConditionVariable(Mutex *m);
    virtual ~ConditionVariable();
    virtual void wakeup(Waiter *w, u32 status);

    void signalled(u64 arg);
    u32 broadcast();
    u32 wait(Thread *t, Waiter *w);
    u32 wait();

    Mutex *m_mutex;
    u32 m_signals;
    u64 m_first;
};
#endif

class Mutex : public WaitQueue {
public:
    Mutex(u32 kind);
    virtual ~Mutex();
    virtual void reorder(Waiter *w);
    virtual void wakeup(Waiter *w, u32 status);
    virtual void enqueue(Waiter *w);
    virtual void remove(Waiter *w);

    u32 unlock(Thread *t);
    u32 unlock();
    u32 unlock(u32 error);
    u32 lock(Thread *t, Waiter *w);
    u32 lock();

    Thread *m_owner;
    u32 m_order;
#ifdef MUTEX_FLAG_BOOL
    bool m_status_call;
#else
    u8 m_status_call;
#endif
};

#define CORE_LOCK(mutex, count, rc)                                     \
    do {                                                                \
        rc = (mutex).lock();                                            \
        if (rc == 4)                                                    \
            rc = 0;                                                     \
        (count)++;                                                      \
    } while (0)
#define CORE_UNLOCK(mutex, count)                                       \
    do {                                                                \
        if (--(count) == 0)                                             \
            (mutex).unlock();                                           \
    } while (0)

class ProtectionPage {
public:
    enum { ACTIVE = 0x400 };

    ProtectionPage(int);
    ProtectionPage(u32 va, u64 size, u64 ra, int);
    ~ProtectionPage();
#ifdef CORE_VA_U64
    u64 virtual_address();
#else
    u32 virtual_address();
#endif
    u64 real_address();
    void set_state(u32 s);
    u32 state();
    u64 size();
    void insert_before(ProtectionPage *p);
    void unlink();

    u64 m_real;
    u32 m_virtual;
    u32 m_state;
    ptr32<ProtectionPage> m_prev;
    ptr32<ProtectionPage> m_next;
    u8 m_shift;
};

class SegmentTable;
class VirtualAddressTable;

class PageTable {
public:
    PageTable();
    ~PageTable();
    void flush_entry(u64 va, class PageEntry *e);
    class SegmentEntry *segment(u64 va);
    bool init(int bits, int low);
    bool load_segment(u64 va);
    void insert_entry(u64 va, class PageEntry *e);
    bool load_page(u64 va);
    bool unmap(u64 va);
    bool enter(u64 va, u64 ra, u32 attr);
#ifdef CORE_PAGE_TABLE_UNIT
    int map(u64 va, u64 ra, u32 state, bool insert);
#else
    bool map(u64 va, u64 ra, u32 state, int insert);
#endif

    SegmentTable *m_segments;
    VirtualAddressTable *m_vat;
    u32 m_vdid;
    u8 m_shift;
    bool m_ready;
    u8 m_low;
};

class VdidTable {
public:
    u32 allocate(PageTable *pt);
    PageTable *get(u32 vdid);
    void release(u32 vdid);
    static u32 vdid_of(u64 avpn);

    PageTable *m_tables[1024];
    PageTable **current;
    u64 m_used[16];
    u32 m_hint;
};
extern VdidTable g_page_table_state;

class AddressSpace;

class AddressProtectionDomain : public CoreLink {
public:
    AddressProtectionDomain(int);
    virtual ~AddressProtectionDomain();

    AddressSpace *getAddressSpace();
    AddressProtectionDomain *next();
    u32 attachAddressSpace(AddressSpace *as);
    void activate();
    u32 page_count();
    ProtectionPage *find_page(u64 va);
    u32 unmap_range(u64 va, u64 size);
    u32 release_pages(ProtectionPage *list);
    u32 insert_pages(ProtectionPage *list);
    long map_range(u64 va, u64 ra, u64 size, u32 state, core_status *st);
    u32 unmapPage(ProtectionPage *page);
    ProtectionPage *mapPage(ProtectionPage *page, core_status *st);
    u32 get_pages(ProtectionPage **pages, int *count, core_status *st);
    AddressSpace *detachAddressSpace(core_status *st);

    PageTable *m_table;
    AddressSpace *m_space;
    ProtectionPage m_pages;
    Mutex m_mutex;
    int m_lock_count;
};

class AddressSpace {
public:
#ifdef ADDRESS_SPACE_CTOR_INT
    AddressSpace(int);
#else
    AddressSpace();
#endif
    virtual ~AddressSpace();

#ifdef UX_PROCESS_UNIT
    bool is_attached(AddressProtectionDomain *apd);
#else
    int is_attached(AddressProtectionDomain *apd);
#endif
    u64 translate(u64 va, core_status *st);
    u32 unmap_page_others(AddressProtectionDomain *apd, ProtectionPage *page);
    u32 map_page_others(AddressProtectionDomain *apd, ProtectionPage *page);
    bool is_active(ProtectionPage *page);
    u32 detach(AddressProtectionDomain *apd);
    u32 attach(AddressProtectionDomain *apd);

    Mutex m_mutex;
    int m_count;
    AddressProtectionDomain m_domains;
    int m_lock_count;
};

class Callback {
public:
    virtual ~Callback() { }
    virtual void call() = 0;

    u64 m_data;
};

class TimeoutCallback : public Callback, public TimerEvent {
public:
    TimeoutCallback(Waitable *q, Waiter *w, u64 time);
    virtual ~TimeoutCallback() { }
    virtual void call();
    virtual void fire();

    Waitable *m_queue;
    Waiter *m_waiter;
};

class HandlerBase {
public:
    HandlerBase();
    virtual ~HandlerBase();
    virtual bool attach_ipi(short irq, u64 arg, u8 flag);
    virtual bool enable(short irq);
    virtual bool attach_both(short irq, u64 arg, u8 flag);
    virtual bool unregister();
    virtual bool mask();
    virtual bool unmask();
    virtual void vfn8();
    virtual void end();

    HandlerBase *m_prev;
    HandlerBase *m_next;
    u32 m_priority;
    short m_irq;
    u8 m_masked;
    u32 m_state;
};

class SchedulerConfig {
public:
    SchedulerConfig();
    u32 m_0, m_4, m_8, m_12, m_16;
};

class CoreConfig : public SchedulerConfig {
public:
    CoreConfig();
    u32 m_priorities;
    u32 m_stack_size;
    u32 m_28;
    u32 m_32;
    u32 m_36;
    u32 m_40;
};

class PagePool;
extern u64 g_core_memory;
extern u32 g_core_memory_size;
void nucleus_boot();
PagePool *page_pool_init(u64 base, u32 size);
void scheduler_init(const CoreConfig *cfg);
void timer_queue_init();
void core_boot(const CoreConfig *cfg);
void context_kinds_init();
void context_resume_init();
void platform_configure(CoreConfig *cfg);
void decrementer_start();
void nucleus_start();
void mmu_start();

#endif
