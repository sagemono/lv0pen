#include "cellos_core.h"
#include "console.h"

extern volatile int g_nucleus_nest;
extern volatile u8 g_dec_lock;

static inline u64 read_msr()
{
    u64 msr;
    __asm__ __volatile__("mfmsr %0" : "=r"(msr));
    return msr;
}

static inline void write_msr_ee(u64 msr)
{
    __asm__ __volatile__("mtmsrd %0,1" : : "r"(msr));
}

inline __attribute__((used)) void nucleus_unlock(u32 state)
{
    int n = g_nucleus_nest;
    (void)n;
    read_msr();
    u8 dec = g_dec_lock;
    g_nucleus_nest = g_nucleus_nest - 1;
    if (state != 0 || dec != 0)
        return;
    write_msr_ee(0x8002);
}

void nucleus_enable()
{
    g_dec_lock = 0;
    write_msr_ee(0x8002);
}

u32 nucleus_lock()
{
    u64 msr = read_msr();
    __asm__ __volatile__("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(0UL));
    int msr_lock = !((msr >> 15) & 1);
    int nest_lock = g_nucleus_nest > 0;
    int dec_lock = g_dec_lock;
    if (nest_lock ? !msr_lock : (msr_lock && !dec_lock)) {
        console_puts("nucleus_lock = ");
        put_long(nest_lock);
        console_puts("\nmsr_lock = ");
        put_long(msr_lock);
        console_puts("\ndec_lock = ");
        put_long(dec_lock);
        console_puts("\n");
    }
    u32 old = g_nucleus_nest;
    g_nucleus_nest = g_nucleus_nest + 1;
    return old;
}

struct NucleusLock {
    u32 m_state;
    NucleusLock();
    ~NucleusLock();
};

NucleusLock::NucleusLock()
{
    m_state = nucleus_lock();
}

NucleusLock::~NucleusLock()
{
    nucleus_unlock(m_state);
}
