#include "hvcall.h"
#include "section.h"
#include "console.h"
#include "ppe_context.h"

#define LV1_NOT_IMPLEMENTED     (-20)

typedef long (*hvcall_handler)(hvcall_frame *f);

u64 g_hvcall_entries[256];
hvcall_handler g_hvcall_handlers[256];

extern __thread u64 t_hvcall_count;
extern __thread u64 *t_hvcall_table;

extern "C" void hvcall_trampoline();

void hvcall_table_init()
{
    t_hvcall_count = 256;
    t_hvcall_table = g_hvcall_entries;
}

u64 not_implemented()
{
    return (u32)LV1_NOT_IMPLEMENTED;
}

void unregister_hvcall(long n)
{
    g_hvcall_entries[n] = *(u64 *)(void *)not_implemented;
}

long dispatch_hvcall(u64 a1, u64 a2, u64 a3, u64 a4, u64 a5, u64 a6, u64 a7, u64 a8)
{
    ppe_context *ctx = current_context();
    hvcall_handler fn = g_hvcall_handlers[ctx->m_r1280[4]];
    if (fn == 0)
        return LV1_NOT_IMPLEMENTED;
    hvcall_frame f;
    f.in[0] = a1;
    f.in[1] = a2;
    f.in[2] = a3;
    f.in[3] = a4;
    f.in[4] = a5;
    f.in[5] = a6;
    f.in[6] = a7;
    f.in[7] = a8;
    f.hdr[0] = (u64)&f.hdr[0];
    f.hdr[1] = (u64)&f.hdr[0];
    {
        hvcall_gate gate;
        fn(&f);
    }
    for (int i = 0; i < 7; i++)
        ctx->m_r1280[9 + i] = f.out[1 + i];
    return f.out[0];
}

void register_hvcalls(int count, hvcall_entry *entries)
{
    for (int i = 0; i < count; i++) {
        u64 def = *(u64 *)(void *)not_implemented;
        u64 tramp = *(u64 *)(void *)hvcall_trampoline;
        int n = entries[i].number;
        u64 old;
        __asm__ volatile("1: ldarx %0,0,%1\n\tcmpd %0,%2\n\tbne- 2f\n\tstdcx. %3,0,%1\n\tbne- 1b\n2:"
                         : "=&r"(old) : "r"(&g_hvcall_entries[n]), "r"(def), "r"(tramp) : "cr0", "memory");
        if (old == def) {
            g_hvcall_handlers[n] = (hvcall_handler)entries[i].handler;
        } else {
            console_puts("PANIC: conflicting interface number: ");
            put_long(entries[i].number);
            console_puts("\n");
        }
    }
}
