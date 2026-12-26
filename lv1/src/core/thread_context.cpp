#define CORE_THREAD_CONTEXT_UNIT
#include "cellos_core.h"

extern Context *g_default_context;
extern u32 g_context_kinds;
extern Context::resume_fn g_context_resume[];

void context_switch(ThreadContext *tc);
void context_save(ThreadContext *tc);
void context_load(ThreadContext *tc);

inline int Context::kind()
{
    for (u32 i = 0; i < g_context_kinds; i++)
        if (g_context_resume[i] == m_resume)
            return i;
    return -1;
}

u8 ThreadContext::first_run()
{
    return m_first_run;
}

Context *ThreadContext::context()
{
    return m_current;
}

inline __attribute__((used)) Context *ThreadContext::active_context()
{
    Context *d = g_default_context;
    if (m_override != 0)
        return m_override;
    if (m_saved != 0)
        return m_saved;
    return d;
}

__attribute__((used)) inline bool ThreadContext::has_override()
{
    return m_saved != 0;
}

__attribute__((used)) inline void Context::reset(int k)
{
    kind();
    resume_fn r = (resume_fn)-1;
    if (k >= 0 && (u32)k < g_context_kinds)
        r = g_context_resume[k];
    m_resume = r;
    m_in_use = 0;
}

inline __attribute__((used)) void raise_fatal(ThreadContext *ctx, int cause, const void *info)
{
    nucleus_lock();
    context_switch(g_core_hooks.on_fatal(ctx, cause, info));
}

terminate_result ThreadContext::_terminate()
{
    context_save(this);
    return TERMINATE_OK;
}

void ThreadContext::resume()
{
    if (!has_override())
        return;
    nucleus_lock();
    active_context()->m_resume(this);
}

ThreadContext::ThreadContext()
{
    m_8 = 0;
    m_16 = 0;
    m_24 = 0;
    m_664 = 0;
    m_override = 0;
    m_saved = 0;
    m_on_exit = 0;
    m_first_run = 1;
    m_context.m_in_use = 1;
    m_on_start = 0;
    m_current = &m_context;
}

void ThreadContext::activate_domain(AddressProtectionDomain *apd)
{
    if (apd == 0 || current_thread() != this)
        return;
    u8 locked = g_scheduler.lock();
    apd->activate();
    if (!locked)
        g_scheduler.unlock();
}

Context *ThreadContext::set_override(Context *c)
{
    if (g_default_context == c)
        return c;
    u8 locked = g_scheduler.lock();
    if (c != 0) {
        int k = c->kind();
        if (k != 5 && k != 6) {
            if (!locked)
                g_scheduler.unlock();
            return g_default_context;
        }
        c->m_in_use = 1;
    }
    Context *old = m_override;
    if (old != 0)
        old->m_in_use = 0;
    Context *saved = m_saved;
    m_override = c;
    if (saved != 0)
        saved->m_in_use = 0;
    m_saved = c;
    if (!locked)
        g_scheduler.unlock();
    return old;
}

ThreadContext::error ThreadContext::apply(ThreadConfig *cfg)
{
    int rc = CONTEXT_INVALID;
    if (cfg->m_72 && cfg->m_73 && cfg->m_74) {
        rc = CONTEXT_UNSUPPORTED;
        if (cfg->m_75 || cfg->m_16 == 0) {
            m_676 = cfg->m_16;
            context_load(this);
            rc = CONTEXT_OK;
        }
    }
    return (error)rc;
}

Context::~Context()
{
    CORE_FATAL_WHILE(m_in_use, 0x60071E, "Thread::Context::~Context(): The target context is used.\n", this);
}

ThreadContext::~ThreadContext()
{
    m_context.m_in_use = 0;
}

int core_page_size()
{
    return 4096;
}

void context_kinds_init()
{
    g_context_kinds = 8;
}

void context_resume_init()
{
}

namespace {
struct context_table_init {
    context_table_init()
    {
        g_default_context = (Context *)1;
        g_context_resume[0] = (Context::resume_fn)-1;
    }
};
context_table_init s_context_table_init;
}
