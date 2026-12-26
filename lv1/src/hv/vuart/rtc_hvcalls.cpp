#include "hvcall.h"
#include "section.h"
#include "vuart_sys.h"
#include "console.h"
#include "cpu.h"
#include "hvcall_record.h"

#define LV1_BUSY                (-9)
#define LV1_HARDWARE_ERROR      (-24)

struct hv_thread_state {
    char pad0[0x548];
    u64 out[8];
};
extern __thread hv_thread_state t_hv_thread;

u64 g_rtc_asked;
u64 g_rtc;
u64 g_rtc_tb;
extern spin_lock g_rtc_lock;
bool g_rtc_busy;

u64 g_version_major;
u64 g_version_minor;

static inline u64 time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while ((u32)tb == 0);
    return tb;
}

u64 lv1_get_rtc()
{
    hvcall_gate gate;
    if (__builtin_expect(!rsx_console_enabled(), 0)) {
        t_hv_thread.out[1] = 0;
        t_hv_thread.out[0] = 0;
        return 0;
    }
    vuart_port *p = g_system_vuart->console_peer();
    if ((u64)(time_msec() - g_rtc_asked) < 100) {
        t_hv_thread.out[1] = g_rtc_tb;
        t_hv_thread.out[0] = g_rtc;
        return 0;
    }
    {
        spin_lock::guard g(&g_rtc_lock);
        if (__builtin_expect(g_rtc_busy, 0))
            return LV1_STATUS(0, LV1_BUSY);
        g_rtc_busy = true;
    }
    struct {
        sysmgr_header h;
        u8 data[4];
    } m;
    m.h.port = 0;
    m.h.reserved2 = 0;
    m.h.reserved4 = 0;
    sysmgr_checksum(&m.h);
    m.h.service = 0x13;
    m.h.version = 1;
    m.h.reserved2 = 0;
    m.h.reserved4 = 0;
    m.h.port = 0;
    m.h.size = 0;
    m.h.capacity = 0;
    *(u32 *)m.data = 0;
    m.h.checksum = sysmgr_checksum(&m.h);
    m.h.size = 1;
    m.h.capacity = 1;
    m.data[0] = 51;
    u64 done = 0;
    u64 r = p->write(&m, 20, &done);
    g_rtc_asked = time_msec();
    if (__builtin_expect(r == 0 && done == 20, 1)) {
        while (p->m_rx_bytes == 0) {
            long start = time_usec();
            while ((u64)(time_usec() - start) < 100)
                ;
        }
        u64 tb = time_base();
        struct {
            sysmgr_header h;
            u8 status;
            u8 pad[3];
            u32 rtc;
        } a;
        a.h.version = 0;
        a.h.capacity = 0;
        a.h.service = 0;
        a.h.reserved2 = 0;
        a.h.reserved4 = 0;
        a.h.size = 0;
        a.h.checksum = sysmgr_checksum(&a.h);
        if (p->read(&a, 24, &done) == 0 && done == 24 && sysmgr_checksum_ok(&a.h)) {
            if (a.status != 0) {
                g_rtc_busy = false;
                return LV1_STATUS(0, LV1_HARDWARE_ERROR);
            }
            g_rtc_busy = false;
            g_rtc = a.rtc;
            g_rtc_tb = tb;
            t_hv_thread.out[1] = tb;
            t_hv_thread.out[0] = a.rtc;
            return 0;
        }
    }
    g_rtc_busy = false;
    return LV1_STATUS(0, LV1_INTERNAL_ERROR);
}

u64 lv1_get_version_info()
{
    hvcall_gate gate;
    t_hv_thread.out[0] = g_version_major << 32 | g_version_minor;
    return 0;
}

HVCALL_RECORD(g_hvcall_232, 232, lv1_get_rtc);
HVCALL_RECORD(g_hvcall_127, 127, lv1_get_version_info);
