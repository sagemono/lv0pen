#define EURUS_BSS_EMIT
#define GELIC_INIT
#define EURUS_SLOTS_VOLATILE
#include "gelic.h"
#include "eurus_request.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

u32 assoc_request::s_busy;
u32 scan_request::s_busy;
u32 cmd_request::s_busy;

int assoc_request::start()
{
    switch (m_step) {
    case 2:
        cmd_01ed(m_a);
        break;
    case 3:
        cmd_1025((u8)m_b);
        break;
    case 4:
        m_step = 0;
        return 0;
    }
    if (m_step == 0)
        return 0;
    return g_eurus_dma->send(m_buffer, 1);
}

int cmd_request::answer(eurus_cmd_frame *f)
{
    u8 *p = f->m_frame;
    if (answer_command(p) != m_command + 1)
        return m_step;
    m_step = 0;
    memcpy_stub(m_data, p + 46, (u16)(le16(be16(p + 52)) + 12));
    g_eurus_scan->on_answer(f);
    return m_step;
}

int cmd_request::claim_one()
{
    return claim(&s_busy);
}

int scan_request::start()
{
    switch (m_step) {
    case 2:
        cmd_1041(g_net_state->m_port->m_mac);
        break;
    case 3:
        m_step = 0;
        return 0;
    }
    if (m_step == 0)
        return 0;
    return g_eurus_dma->send(m_buffer, 1);
}

int cmd_request::start()
{
    return g_eurus_dma->send(m_buffer, 1);
}

int scan_request::answer(eurus_cmd_frame *)
{
    m_step++;
    g_eurus_cmd->submit(this);
    return m_step;
}

int assoc_request::answer(eurus_cmd_frame *)
{
    m_step++;
    g_eurus_cmd->submit(this);
    return m_step;
}

assoc_request::assoc_request(u64 rate, bool long_preamble)
{
    m_a = rate;
    m_b = long_preamble;
}

static const u8 eurus_rates[14] = {
    0x02, 0x04, 0x0B, 0x0C, 0x12, 0x16, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C, 0x00, 0x00
};
int eurus_bss::copy_rates(const u8 *rates, u64 n, u8 *out)
{
    u8 *o = out;
    for (u32 i = 0; i < n; i++) {
        u8 r = rates[i];
        u32 j;
        for (j = 0; j < 14; j++)
            if (eurus_rates[j] == (r & 0x7F))
                break;
        if (j == 14)
            continue;
        for (j = 0; j < 16; j++)
            if (out[j] == r)
                break;
        if (j == 16)
            *o++ = r;
    }
    return 0;
}

void eurus_bss::get_ies(u8 **p, u64 *n)
{
    u8 *r = m_rec;
    *p = r + 21;
    *n = be16(r) - 19;
}

int eurus_bss::next_ie(u8 id, u8 **p, u64 *n, u64 *pos)
{
    u8 *r = m_rec;
    u64 at = *pos;
    u64 len = ((u64)r[0] << 8 | r[1]) - 19;
    if (len <= at)
        return -17;
    u64 left = len - at;
    u8 *ies = r + 21;
    u8 *ie = ies + at;
    u32 acc = 0;
    u64 off = 0;
    for (;;) {
        u32 o = off;
        u8 *e = ie + off;
        if (off + 2 > left)
            break;
        u32 sz = e[1] + 2;
        acc += sz;
        off = acc;
        if (left < off)
            break;
        if (ie[o] == id) {
            *n = e[1];
            *p = e + 2;
            *pos += off;
            return 0;
        }
    }
    return -6;
}

struct bss_head {
    u16 m_length;
    u8 m_pad[15];
    u16 m_beacon;
    u16 m_capability;
} __attribute__((packed, may_alias));

void eurus_bss::set(u8 *rec)
{
    if (m_ready)
        return;
    m_rec = rec;
    bss_head *h = (bss_head *)rec;
    h->m_length = le16(h->m_length);
    ((bss_head *)m_rec)->m_beacon = le16(((bss_head *)m_rec)->m_beacon);
    ((bss_head *)m_rec)->m_capability = le16(((bss_head *)m_rec)->m_capability);
    m_ready = true;
}

int eurus_bss::find_element(u8 id, u8 **p, u64 *n)
{
    u64 len = ie_length();
    int rc = -17;
    if (__builtin_expect(len != 0, 1)) {
        u8 *ie = ies();
        u64 off = 0;
        rc = -6;
        u32 acc = 0;
        for (;;) {
            u8 *e = ie + off;
            if (off + 2 > len)
                break;
            u8 l = e[1];
            u32 sz = l + 2;
            acc += sz;
            u64 next = acc;
            if (next > len)
                break;
            if (ie[off] == id) {
                *p = e;
                *n = (u64)l + 2;
                rc = 0;
                break;
            }
            off = next;
        }
    }
    return rc;
}

static inline bool has_rate(const u8 *e, u8 rate)
{
    u8 n = e[1];
    if (n == 0)
        return false;
    for (u32 i = 0; i < n; i++)
        if ((e[2 + i] & 0x7F) == rate)
            return true;
    return false;
}

bool eurus_bss::has_54m()
{
    u8 *e;
    u64 n;
    if (find_ie(1, &e, &n) == 0 && has_rate(e, 0x6C))
        return true;
    if (find_ie(50, &e, &n) == 0 && has_rate(e, 0x6C))
        return true;
    return false;
}

static const u8 rsn_ccmp_oui[4] = { 0x00, 0x0F, 0xAC, 0x04 };
static const u8 wpa_oui[4] = { 0x00, 0x50, 0xF2, 0x01 };

static inline bool same4(const u8 *a, const u8 *b)
{
    for (int i = 0; i < 4; i++)
        if (a[i] != b[i])
            return false;
    return true;
}

u32 eurus_bss::security()
{
    u8 *e;
    u64 n;
    if (find_ie(48, &e, &n) == 0) {
        u8 *end = e + e[1] + 2;
        if (e + 8 < end) {
            if (same4(e + 4, rsn_ccmp_oui))
                return 0x402;
            u8 *s = e + 10;
            if (s < end) {
                u16 count = le16(*(u16 *)(e + 8));
                if (s + 4 * count < end) {
                    for (u16 i = 0; i < count; i++, s += 4)
                        if (same4(s, rsn_ccmp_oui))
                            return 0x402;
                    return 0x401;
                }
            }
        }
    }
    u32 sec = 0;
    u64 at = 0;
    u8 *r = m_rec;
    for (;;) {
        u64 len = ((u64)r[0] << 8 | r[1]) - 19;
        if (at >= len)
            break;
        u64 left = len - at;
        u8 *ie = r + 21 + at;
        u64 off = 0;
        bool found = false;
        while (off + 2 <= left) {
            u8 *x = ie + off;
            u64 o = off;
            off = (u32)(off + x[1] + 2);
            if (left < off)
                break;
            if (ie[o] != 221)
                continue;
            u8 *end = x + x[1] + 2;
            if (end >= x + 6 && same4(x + 2, wpa_oui)) {
                u8 *g = x + 8;
                if (end >= g && x + 12 <= end && g[0] == 0 && g[1] == 0x50 && g[2] == 0xF2) {
                    switch (g[3]) {
                    case 1: sec = 0x101; break;
                    case 2: sec = 0x201; break;
                    case 4: sec = 0x202; break;
                    case 5: sec = 0x102; break;
                    }
                }
                u8 *c = x + 12;
                if (end >= c) {
                    u16 count = le16(*(u16 *)g);
                    u8 *s = x + 14;
                    for (u32 i = 0; count != 0 && x + 18 <= end; ) {
                        if (s[0] == 0 && s[1] == 0x50 && s[2] == 0xF2) {
                            if (s[3] == 2)
                                sec = 0x201;
                            else if (s[3] == 4)
                                sec = 0x202;
                        }
                        if (count == ++i || end < s + 8)
                            break;
                        s += 4;
                    }
                }
            }
            found = true;
            break;
        }
        if (!found)
            break;
        at += off;
    }
    if (sec != 0)
        return sec;
    return (r[20] & 0x10) != 0 ? 0x100 : 0;
}

void *eurus_cmd::allocate()
{
    for (u32 i = 0; i < 4; i++) {
        if (m_slots[i].m_free) {
            m_slots[i].m_free = false;
            return m_slots[i].m_request;
        }
    }
}

void eurus_cmd::release(void *p)
{
    for (u32 i = 0; i < 4; i++) {
        if (m_slots[i].m_request == (eurus_request *)p) {
            m_slots[i].m_free = true;
            return;
        }
    }
}
