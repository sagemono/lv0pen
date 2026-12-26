#include "ux_pthread.h"
#include "console.h"
#include "ux_timer.h"

#define PTHREAD_CC "../src/UX/Kernel/PThread.cc"

class PagePool {
public:
    u32 freePages(u64 addr, u32 npages);
    u64 allocateContiguousPages(u32 npages, u64 align, core_status *st);
};
extern PagePool *g_page_pool;

u32 allocate_thread_slot();
u64 core_time();

extern u64 g_user_stack_size;
extern u64 g_user_stack_base;
extern u8 g_signal_default[193];
void process_get_handler(Process *p, int sig, void **h) __asm__("_ZN7Process11get_handlerElPm");
typedef long (*ux_syscall)(u64, u64, u64, u64, u64, u64, u64, u64);
extern ux_syscall g_syscall_table[37];
struct pmpi_frame;
int pmpi_dispatch(pmpi_frame *f);
class fs_file;
class select_waiter {
public:
    void notify(fs_file *f, int kind);
};

void user_mode_resume(ThreadContext *tc);

struct pthread_loader_view {
    char *m_file;
};

static inline pthread_regs *regs_of(Context *c)
{
    return (pthread_regs *)c->m_regs;
}

struct pthread_exception {
    u32 code;
    u32 dsisr;
    u64 dar;
};

int PThread::init()
{
    int rc = 13;
    if (this != 0) {
        rc = m_status;
        if (rc != 0)
            delete this;
    }
    return rc;
}

void PThread::clear_signal(int sig)
{
    m_pending[(sig - 1) / 64] &= ~(1UL << ((sig - 1) % 64));
}

bool PThread::signal_pending(int sig)
{
    return (m_pending[(sig - 1) / 64] >> ((sig - 1) % 64)) & 1;
}

void PThread::set_entry(u64 entry, u64 arg)
{
    ThreadConfig *c = &m_config;
    c->entry = (void (*)(void *))entry;
    c->m_73 = 1;
    c->arg = (void *)arg;
}

void PThread::wake(int status)
{
    if (m_flags & 1) {
        m_wake_status = status;
        m_wait_on = 0;
        m_cv.broadcast();
        m_run_start = 0;
    }
}

void PThread::stack_trace()
{
    u64 sp = regs_of(active_context())->gpr[1];
    Process *p = m_process;
    ux_printf("\n[ Stack trace ]\n");
    for (u64 f = p->translate(sp); f != 0; f = p->translate(sp)) {
        u64 *fr = (u64 *)f;
        ux_printf("  0x%016x: 0x%016x", sp, fr[0]);
        if (fr[0] == 0) {
            ux_printf("\n");
            return;
        }
        ux_printf(" 0x%016x\n", fr[2]);
        sp = fr[0];
    }
}

void print_registers(pthread_regs *r)
{
    ux_printf("  SRR0 = 0x%016p  SRR1 = 0x%016p\n", r->srr0, r->srr1);
    ux_printf("  r0   = 0x%016p", r->gpr[0]);
    ux_printf("  r1   = 0x%016p\n", r->gpr[1]);
    ux_printf("  r2   = 0x%016p", r->gpr[2]);
    ux_printf("  r3   = 0x%016p\n", r->gpr[3]);
    ux_printf("  r4   = 0x%016p", r->gpr[4]);
    ux_printf("  r5   = 0x%016p\n", r->gpr[5]);
    ux_printf("  r6   = 0x%016p", r->gpr[6]);
    ux_printf("  r7   = 0x%016p\n", r->gpr[7]);
    ux_printf("  r8   = 0x%016p", r->gpr[8]);
    ux_printf("  r9   = 0x%016p\n", r->gpr[9]);
    ux_printf("  r10  = 0x%016p", r->gpr[10]);
    ux_printf("  r11  = 0x%016p\n", r->gpr[11]);
    ux_printf("  r12  = 0x%016p", r->gpr[12]);
    ux_printf("  r13  = 0x%016p\n", r->gpr[13]);
    ux_printf("  r14  = 0x%016p", r->gpr[14]);
    ux_printf("  r15  = 0x%016p\n", r->gpr[15]);
    ux_printf("  r16  = 0x%016p", r->gpr[16]);
    ux_printf("  r17  = 0x%016p\n", r->gpr[17]);
    ux_printf("  r18  = 0x%016p", r->gpr[18]);
    ux_printf("  r19  = 0x%016p\n", r->gpr[19]);
    ux_printf("  r20  = 0x%016p", r->gpr[20]);
    ux_printf("  r21  = 0x%016p\n", r->gpr[21]);
    ux_printf("  r22  = 0x%016p", r->gpr[22]);
    ux_printf("  r23  = 0x%016p\n", r->gpr[23]);
    ux_printf("  r24  = 0x%016p", r->gpr[24]);
    ux_printf("  r25  = 0x%016p\n", r->gpr[25]);
    ux_printf("  r26  = 0x%016p", r->gpr[26]);
    ux_printf("  r27  = 0x%016p\n", r->gpr[27]);
    ux_printf("  r28  = 0x%016p", r->gpr[28]);
    ux_printf("  r29  = 0x%016p\n", r->gpr[29]);
    ux_printf("  r30  = 0x%016p", r->gpr[30]);
    ux_printf("  r31  = 0x%016p\n", r->gpr[31]);
    ux_printf("  LR   = 0x%016p  CTR  = 0x%016p\n", r->lr, r->ctr);
    ux_printf("  CR   = 0x%08p          XER  = 0x%08p\n", r->cr, r->xer);
}

void print_registers_spaced(pthread_regs *r)
{
    ux_printf("  SRR0 = 0x%016p  SRR1 = 0x%016p\n", r->srr0, r->srr1);
    ux_printf("  r0   = 0x%016p  ", r->gpr[0]);
    ux_printf("  r1   = 0x%016p\n", r->gpr[1]);
    ux_printf("  r2   = 0x%016p  ", r->gpr[2]);
    ux_printf("  r3   = 0x%016p\n", r->gpr[3]);
    ux_printf("  r4   = 0x%016p  ", r->gpr[4]);
    ux_printf("  r5   = 0x%016p\n", r->gpr[5]);
    ux_printf("  r6   = 0x%016p  ", r->gpr[6]);
    ux_printf("  r7   = 0x%016p\n", r->gpr[7]);
    ux_printf("  r8   = 0x%016p  ", r->gpr[8]);
    ux_printf("  r9   = 0x%016p\n", r->gpr[9]);
    ux_printf("  r10  = 0x%016p  ", r->gpr[10]);
    ux_printf("  r11  = 0x%016p\n", r->gpr[11]);
    ux_printf("  r12  = 0x%016p  ", r->gpr[12]);
    ux_printf("  r13  = 0x%016p\n", r->gpr[13]);
    ux_printf("  r14  = 0x%016p  ", r->gpr[14]);
    ux_printf("  r15  = 0x%016p\n", r->gpr[15]);
    ux_printf("  r16  = 0x%016p  ", r->gpr[16]);
    ux_printf("  r17  = 0x%016p\n", r->gpr[17]);
    ux_printf("  r18  = 0x%016p  ", r->gpr[18]);
    ux_printf("  r19  = 0x%016p\n", r->gpr[19]);
    ux_printf("  r20  = 0x%016p  ", r->gpr[20]);
    ux_printf("  r21  = 0x%016p\n", r->gpr[21]);
    ux_printf("  r22  = 0x%016p  ", r->gpr[22]);
    ux_printf("  r23  = 0x%016p\n", r->gpr[23]);
    ux_printf("  r24  = 0x%016p  ", r->gpr[24]);
    ux_printf("  r25  = 0x%016p\n", r->gpr[25]);
    ux_printf("  r26  = 0x%016p  ", r->gpr[26]);
    ux_printf("  r27  = 0x%016p\n", r->gpr[27]);
    ux_printf("  r28  = 0x%016p  ", r->gpr[28]);
    ux_printf("  r29  = 0x%016p\n", r->gpr[29]);
    ux_printf("  r30  = 0x%016p  ", r->gpr[30]);
    ux_printf("  r31  = 0x%016p\n", r->gpr[31]);
    ux_printf("  LR   = 0x%016p  CTR  = 0x%016p\n", r->lr, r->ctr);
    ux_printf("  CR   = 0x%08p          XER  = 0x%08p\n", r->cr, r->xer);
}

void PThread::on_exception(int cause, u64 info)
{
    UX_ERROR(PTHREAD_CC, 635, "PThread::onStop(): cause = %d, info = %p\n", cause, info);
    if (cause == 4) {
        const fatal_info *fi = (const fatal_info *)info;
        UX_ERROR(PTHREAD_CC, 643, "CAUSE_TARGET_DELETION: %s\n", fi->message);
        UX_ERROR(PTHREAD_CC, 644, "CAUSE_TARGET_DELETION: %p\n", fi->object);
    }
    Thread::on_exception(cause, info);
}

void PThread::vfn8()
{
    Thread::vfn8();
}

void PThread::on_event10()
{
    UX_ERROR(PTHREAD_CC, 615, "PThread::onException(): this = %p\n", this);
    Context *c = context();
    print_registers_spaced(regs_of(c));
    dump_stack_trace((stack_frame *)c->m_regs[3]);
}

void PThread::on_event7()
{
    m_detached = 1;
    if (m_process != 0)
        m_process->split_console();
    if (has_override())
        resume();
}

void PThread::start()
{
    configure(&m_config);
    Thread::start(&m_relay);
}

PThread::PThread(u32 kind, u64 stack_pages, PThread *parent)
    : Thread(0, 0), m_status(-1), m_process(0), m_kstack(0),
      m_kstack_pages(stack_pages), m_user_stack(0), m_run_start(0),
      m_cv(&g_ux_lock), m_kcontext(5)
{
    m_config.entry = 0;
    m_config.arg = 0;
    m_config.m_32 = 0;
    m_config.m_56 = 0;
    m_config.m_16 = 0;
    m_config.m_48 = 0;
    m_config.m_52 = 0;
    m_config.m_24 = 0;
    m_config.m_40 = 0;
    m_config.m_64 = 0;
    m_config.m_72 = 0;
    m_config.m_73 = 0;
    m_config.m_74 = 0;
    m_config.m_75 = 0;
    m_detached = 0;
    m_in_signal = 0;
    m_has_saved = 0;
    m_wait_on = 0;
    m_wake_status = 0;

    core_status st(0, 0);
    m_kstack = g_page_pool->allocateContiguousPages(stack_pages, 1, &st);
    if (m_kstack == ~0UL) {
        m_status = 13;
        return;
    }
    if (kind == PTHREAD_KERNEL) {
        set_flags(g_kernel_thread_slot);
        m_config.m_74 = 1;
        m_config.m_24 = 0;
        m_config.m_32 = (stack_pages * g_page_size + m_kstack - 31) & ~0xFUL;
        setBasePriority(0, 0);
    } else if (kind == PTHREAD_USER) {
        set_flags(g_user_thread_slot);
        set_on_exit(on_exit);
        set_on_start(on_start);
        m_config.m_24 = 0;
        m_config.m_74 = 1;
        m_config.m_75 = 1;
        m_config.m_56 = (g_user_stack_size + g_user_stack_base - 15) & ~7UL;
        m_config.m_32 = (stack_pages * g_page_size + m_kstack - 31) & ~0xFUL;
        setBasePriority(10, 0);
        if (parent != 0) {
            m_run_start = parent->m_run_start;
            m_in_signal = parent->m_in_signal;
            m_has_saved = parent->m_has_saved;
            if (m_has_saved)
                memcpy_stub(m_saved, parent->m_saved, sizeof m_saved);
        }
    }
    m_config.m_16 = kind;
    m_config.m_72 = 1;
    m_sigmask[0] = 0;
    m_sigmask[2] = 0;
    m_sigmask[1] = 0;
    m_pending[0] = 0;
    m_pending[2] = 0;
    m_pending[1] = 0;
    m_status = 0;
}

PThread *PThread::next_dead()
{
    u64 t = 0;
    g_dead_threads.receive(&t);
    return (PThread *)t;
}

PThread *PThread::create(u64 stack_pages, PThread *parent, u32 kind)
{
    return new (std::nothrow) PThread(kind, stack_pages, parent);
}

bool PThread::attach(AddressProtectionDomain *apd)
{
    core_status st(0, 0);
    PagePool *pool = g_page_pool;
    int ok = 0;
    u64 page = pool->allocateContiguousPages(3, 1, &st);
    if (page != ~0UL) {
        if (apd->map_range(g_user_stack_base, page, g_user_stack_size, 11, &st) == -1) {
            pool->freePages(page, 3);
            return false;
        }
        ok = 1;
        m_user_stack = page;
    }
    return ok;
}

PThread::~PThread()
{
    if (m_kstack != 0)
        if (m_kstack != ~0UL)
            g_page_pool->freePages(m_kstack, m_kstack_pages);
    if (m_user_stack != 0)
        if (m_user_stack != ~0UL)
            g_page_pool->freePages(m_user_stack, 3);
    set_override(0);
}

void PThread::on_start(Thread *)
{
}

void PThread::exit(int code)
{
    ThreadContext *c = current_context();
    PThread *t = static_cast<PThread *>(static_cast<Thread *>(c));
    t->m_first_run = 1;
    u32 s = g_ux_lock.lock();
    Thread::set_dispatchable(0);
    t->m_process->terminate(code);
    Thread::set_dispatchable(1);
    g_ux_lock.unlock(s);
    u32 st = Thread::state();
    if (st - 1 <= 1)
        t->_terminate();
}

void PThread::on_event11()
{
    ux_printf("\n[ Exception in user mode ] ");
    ux_printf("\"%s\" pid = %d\n",
              ((pthread_loader_view *)m_process->m_loader)->m_file + 586, m_process->m_pid);
    Context *c = active_context();
    pthread_exception *e = (pthread_exception *)&c->m_regs[70];
    u32 code = e->code;
    switch (code) {
    case 2:
    case 3:
    case 4:
    case 5:
        ux_printf("  [segmentation fault] (code = %p)\n", code);
        break;
    case 7:
        ux_printf("  [alignment violation] (code = %p)\n", code);
        break;
    case 8:
        ux_printf("  [program exception] (code = %p)\n", code);
        break;
    case 9:
        ux_printf("  [floating point exception] (code = %p)\n", code);
        break;
    default:
        ux_printf("%s(%d)\nFATAL> ", PTHREAD_CC, 592);
        ux_printf("  !! unexpected exception !! (code = %p)\n", e->code);
        break;
    }
    ux_printf("  DSISR = %p, DAR = %p\n\n", e->dsisr, e->dar);
    print_registers(regs_of(c));
    stack_trace();
    u32 s = g_ux_lock.lock();
    Thread::set_dispatchable(0);
    m_process->terminate(0);
    Thread::set_dispatchable(1);
    g_ux_lock.unlock(s);
}

void PThread::send_signal(int sig)
{
    m_pending[(sig - 1) / 64] |= 1UL << ((sig - 1) % 64);
    if (!(m_flags & 1))
        return;
    void *h = 0;
    process_get_handler(m_process, sig, &h);
    if (h == (void *)1)
        return;
    if (h == 0 && g_signal_default[sig] != 0 && g_signal_default[sig] != 1)
        return;
    select_waiter *w = (select_waiter *)m_wait_on;
    if (w != 0)
        w->notify(0, 2);
    else if (m_flags & 1) {
        m_wake_status = 2;
        m_wait_on = 0;
        m_cv.broadcast();
        m_run_start = 0;
    }
}

int PThread::pending()
{
    return first_signal();
}

int PThread::sleep(void *on, int interruptible)
{
    if (interruptible && first_signal() != 0)
        return 2;
    m_wait_on = on;
    m_cv.wait();
    return m_wake_status;
}

void PThread::sigreturn()
{
    m_in_signal = 0;
    for (;;) {
        int sig = next_signal();
        if (sig == 0)
            break;
        void *h;
        process_get_handler(m_process, sig, &h);
        if (h != (void *)1 && (h != 0 || g_signal_default[sig] != 2))
            return;
        m_pending[(sig - 1) / 64] &= ~(1UL << ((sig - 1) % 64));
    }
    ux_memcpy(active_context()->m_regs, m_saved, sizeof m_saved);
    m_has_saved = 0;
}

void PThread::deliver_signals()
{
    for (;;) {
        int sig = next_signal();
        if (sig == 0)
            return;
        m_pending[(sig - 1) / 64] &= ~(1UL << ((sig - 1) % 64));
        void *h;
        process_get_handler(m_process, sig, &h);
        if (h == (void *)1)
            continue;
        if (h == 0) {
            u8 action = g_signal_default[sig];
            if (action == 2 || action == 4 || action == 3)
                continue;
            const u64 *fn = (const u64 *)(void *)exit;
            Context *c = has_override() ? active_context() : context();
            if (!m_detached)
                *(u64 *)&c->m_resume = *(const u64 *)(void *)user_mode_resume;
            pthread_regs *r = regs_of(c);
            r->srr1 &= ~0x4030UL;
            r->srr0 = fn[0];
            r->gpr[1] = m_kstack + 4096;
            r->gpr[3] = 0;
            r->gpr[2] = fn[1];
            return;
        }
        m_in_signal = 1;
        Context *c = has_override() ? active_context() : context();
        if (!m_has_saved) {
            ux_memcpy(m_saved, c->m_regs, sizeof m_saved);
            m_has_saved = 1;
        } else
            ux_memcpy(c->m_regs, m_saved, sizeof m_saved);
        const u64 *entry = (const u64 *)m_process->translate((u64)h);
        pthread_regs *r = regs_of(c);
        r->srr0 = entry[0];
        r->lr = 0x80000000UL;
        r->gpr[1] -= 128;
        r->gpr[3] = sig;
        return;
    }
}

void PThread::on_exit(Thread *thread)
{
    PThread *t = static_cast<PThread *>(thread);
    if (t->m_run_start == 0)
        t->m_run_start = core_time();
    if (t->set_flags(0) == g_user_thread_slot && t->m_process != 0) {
        ux_timer::first()->check();
        start_idle_timer();
    }
    if (!t->has_override() && !t->m_in_signal)
        t->deliver_signals();
}

void PThread::on_event12()
{
    pthread_regs *r = regs_of(active_context());
    u64 num = r->gpr[11];
    u64 a0 = r->gpr[3], a1 = r->gpr[4], a2 = r->gpr[5], a3 = r->gpr[6];
    u64 a4 = r->gpr[7], a5 = r->gpr[8], a6 = r->gpr[9], a7 = r->gpr[10];
    u32 s = g_ux_lock.lock();
    if (num > 36)
        pmpi_dispatch((pmpi_frame *)r);
    else {
        long rc = g_syscall_table[num](a0, a1, a2, a3, a4, a5, a6, a7);
        if (num != 0)
            r->gpr[3] = rc;
    }
    if (!m_in_signal && m_process != 0 && !m_process->is_zombie())
        deliver_signals();
    g_ux_lock.unlock(s);
}

static u64 g_dead_buffer[32];
MessageQueue g_dead_threads(g_dead_buffer, sizeof g_dead_buffer, 1, 1);
u32 g_kernel_thread_slot = allocate_thread_slot();
u32 g_user_thread_slot = allocate_thread_slot();
Mutex g_ux_lock(0);
