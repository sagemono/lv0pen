typedef unsigned long u64;

u64 g_spu_ids[8];
unsigned int g_spu_count;
unsigned int g_reserved_spu_count;

u64 get_spu_id(u64 index)
{
    return g_spu_ids[index];
}

int get_max_spu_count()
{
    return 8;
}

unsigned int get_spu_count()
{
    return g_spu_count;
}

unsigned int get_reserved_spu_count()
{
    return g_reserved_spu_count;
}

#include "loader_param.h"
#include "console.h"
#include "heap.h"
#include "logger.h"

struct memory_root;
struct spu_info {
    unsigned int m_index;
    unsigned int m_unit_id;
    memory_root *m_root;
    u64 m_ps;
    u64 m_priv1;
    bool m_usable;
    bool m_system;
    unsigned int m_reserved;
};

spu_info *g_spus[8];
extern const unsigned int g_spu_unit_ids[8];
extern const unsigned int g_spu_order[8];

void spu_configure(memory_root *root)
{
    u64 bp = bp_base(loader_params());
    u64 faultbm = 0;
    if ((unsigned char)loader_param_get(loader_params(), "be.0.spu.faultbm", &faultbm) == 0)
        abend("FAIL: Loader parameter 'be.0.spu.faultbm' is required.");
    u64 cfg = 0xFFFFFFFFUL;
    loader_param_get(loader_params(), "sys.cellos.spu.configure", &cfg);
    if ((cfg & 0x80000000) == 0) {
        if (cfg & 0x4000000)
            faultbm = (u32)faultbm | ((cfg & 0xFF00) ^ 0xFF00) << 24;
        if (cfg & 0x2000000)
            faultbm = (faultbm & 0xFFFFFFFF00000000UL) | ((cfg & 0xFF) ^ 0xFF);
    }
    u64 system = ~(faultbm >> 32 | 0xFFFFFFFF00000000UL);
    u64 usable = ~(faultbm | 0xFFFFFFFF00000000UL) | system;
    u64 bit = 128;
    for (u64 i = 0; i != 8; i++, bit >>= 1) {
        spu_info *s = (spu_info *)cpu_allocate(sizeof(spu_info), 0);
        if (s != 0) {
            s->m_unit_id = g_spu_unit_ids[i];
            s->m_ps = bp | i << 19;
            s->m_priv1 = bp | i << 13 | 0x400000;
            s->m_usable = (long)(usable & bit) > 0;
            s->m_system = (long)(system & bit) > 0;
            s->m_reserved = 0;
            s->m_index = i;
            s->m_root = root;
        }
        g_spus[i] = s;
        if (s == 0)
            abend_memory_shortage();
        if (s->m_usable)
            g_spu_count++;
        if (s->m_system && ++g_reserved_spu_count > 1)
            abend("FAIL: Lv-1 does not support system SPEs more than 2.");
    }
    u64 start = 0;
    for (u64 i = 0; i < 8; i++)
        if (g_spus[g_spu_order[i]]->m_system) {
            start = (i + 1) & 7;
            break;
        }
    unsigned int n = 0;
    for (u64 i = 0; i < 8; i++) {
        spu_info *s = g_spus[g_spu_order[(start + i) & 7]];
        if (s->m_usable) {
            g_spu_ids[n] = (u64)s;
            s->m_reserved = n++ > 5;
        }
    }
    if ((cfg & 0x80000000) == 0 && (cfg & 0x1000000) != 0) {
        for (unsigned int i = 0; i < g_spu_count; i++) {
            spu_info *s = (spu_info *)g_spu_ids[i];
            console_puts("SPE");
            put_long(s->m_index);
            console_puts("=(unit_id=");
            g_console.set_base(10);
            put_long(s->m_unit_id);
            console_puts(",resv_id=");
            g_console.set_base(10);
            put_long(i);
            if (s->m_system)
                console_puts(",system");
            else
                console_puts(",normal");
            console_puts(")\n");
        }
    }
}
