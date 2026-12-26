#define GELIC_INIT
#include "gelic.h"
#include "addr_pair.h"
#include "memory_segment.h"
#include "net_segment_lock.h"

class lpar_page {
public:
    memory_segment *m_seg;
    bool m_held;

    lpar_page() : m_seg(0), m_held(false) { }
    u8 *map(u64 addr)
    {
        if ((addr & 0xFFF) != 0)
            return 0;
        m_seg = (memory_segment *)segments_of(t_partition)->get_containing(addr, false);
        if (m_seg == 0)
            return 0;
        segment_lock g(&m_seg->m_lock);
        while (m_seg->m_done < m_seg->m_end) {
            g.release();
            m_seg->settle(m_seg->m_end);
            g.acquire();
        }
        page_store *t;
        if (m_seg->m_class_name != g_memory_segment_kind || (t = m_seg->m_store) == 0) {
            m_held = false;
            return 0;
        }
        u64 off = addr - m_seg->m_key;
        m_seg->add_user();
        u8 *p = (u8 *)t->real(off);
        m_held = true;
        return p;
    }
    ~lpar_page()
    {
        if (m_held) {
            segment_lock g(&m_seg->m_lock);
            while (m_seg->m_done < m_seg->m_end) {
                g.release();
                m_seg->settle(m_seg->m_end);
                g.acquire();
            }
            m_seg->remove_user();
        }
    }
};

static inline u64 be16(const u8 *p)
{
    return p[1] | (u64)p[0] << 8;
}
static inline bool lv1_memeq(const u8 *a, const u8 *b, int n)
{
    for (int i = 0; i < n; i++)
        if (a[i] != b[i])
            return false;
    return true;
}
static inline u16 bswap16(u16 x)
{
    return le32((u32)x << 16);
}

static const u8 wpa_ccmp[4] = { 0x00, 0x50, 0xF2, 0x04 };
static const u8 rsn_ccmp[4] = { 0x00, 0x0F, 0xAC, 0x04 };
static const u8 wpa_tkip[4] = { 0x00, 0x50, 0xF2, 0x02 };
static const u8 wpa_tkip_group[4] = { 0x00, 0x50, 0xF2, 0x02 };
static const u8 rsn_tkip[4] = { 0x00, 0x0F, 0xAC, 0x02 };
static const u8 rsn_tkip_group[4] = { 0x00, 0x0F, 0xAC, 0x02 };

eurus_station::~eurus_station()
{
}

class assoc_request : public eurus_request {
public:
    assoc_request(u64 rate, bool long_preamble);
    ~assoc_request();
    int start();
    int answer(eurus_cmd_frame *f);
};

class scan_request : public eurus_request {
public:
    static u32 s_busy;
    scan_request() { }
    ~scan_request() { s_busy = 0; }
    int start();
    int answer(eurus_cmd_frame *f);
};

int eurus_station::associate(u64 a, u64 b, u64 *tag)
{
    if (a != 0)
        return -17;
    if (b != 0)
        return -17;
    eurus_bss *n = bss((u32)m_current);
    if (n == 0)
        return -6;
    bool fast = n->has_54m();
    u8 *rec = n->m_rec;
    u8 *buf = m_buf;
    eurus_cmd *c = g_eurus_cmd;
    u64 cap = rec[20] | (u64)rec[19] << 8;
    for (int i = 0; i < 13; i++)
        buf[i] = 0;
    eurus_request *r;
    {
        spin_lock::lock g(&c->m_lock);
        r = new (g_eurus_nothrow) assoc_request(fast ? 2 : 1, (cap & 0x20) == 0);
    }
    int rc = g_eurus_cmd->submit(r);
    if (rc == 0) {
        u64 t = ++m_tag;
        if (t == 0) {
            t = 1;
            m_tag = 1;
        }
        *tag = t;
        m_state = 2;
        m_command = 0x1001;
        m_status = 0;
        rc = g_eurus_cmd->send(0x1001, m_buf, 13);
    }
    return rc;
}

void eurus_station::on_answer(eurus_cmd_frame *f)
{
    spin_lock::lock g(&m_lock);
    if (!m_up)
        return;
    u8 *p = f->m_frame;
    m_command = bswap16(be16(p + 46));
    m_length = (u16)(bswap16(be16(p + 52)) + 12);
    m_status = bswap16(be16(p + 50));
    if (m_command == 0x1036)
        m_state = 4;
    else
        m_state = 3;
    g_gelic_irq->m_extra |= 0x80000000UL;
}

void eurus_station::reset()
{
    spin_lock::holder g(&m_lock);
    m_state = 1;
}

void eurus_station::up()
{
    spin_lock::lock g(&m_lock);
    if (m_up)
        return;
    for (u32 i = 0; i < 16; i++)
        m_bss[i].clear();
    m_wep_set = false;
    m_wpa_set = false;
    m_common_set = false;
    if (m_state != 0) {
        m_state = 1;
        m_current = 16;
        m_tag = 0;
        m_command = 0;
        m_bssid = 0;
        if (g_eurus_cmd->init_ring(m_ring_mem, 1024) == 0)
            m_up = true;
    } else {
        m_current = 16;
        m_tag = 0;
        m_command = 0;
        m_bssid = 0;
        if (g_eurus_cmd->init_ring(m_ring_mem, 1024) == 0)
            m_up = true;
    }
}

int eurus_station::get_status(u64 *mode, u64 *more)
{
    spin_lock::lock g(&m_lock);
    if (!m_up)
        return -16;
    u32 kind = 0, value = 0;
    int rc = g_eurus_cmd->pop_event(&kind, &value, more);
    if (rc != 0)
        return rc;
    *mode = 0;
    switch (kind) {
    case 32:
    case 64:
        if (value == 1)
            *mode = 4;
        break;
    case 128:
        switch (value) {
        case 1: *mode = 8; break;
        case 2: *mode = 16; break;
        case 4: *mode = 2; break;
        case 32: *mode = 32; break;
        case 64: *mode = 64; break;
        }
        break;
    case 0x80000000:
        if (value == 1)
            *mode = 1;
        break;
    }
    return rc;
}

void eurus_station::down()
{
    spin_lock::lock g(&m_lock);
    if (!m_up)
        return;
    g_eurus_cmd->reset_ring();
    m_up = false;
}

void eurus_station::on_event(const u32 *e)
{
    spin_lock::lock g(&m_lock);
    if (!m_up)
        return;
    const eurus_event_head *h = (const eurus_event_head *)e;
    if (le32(h->kind) == 0x80 && le32(h->value) == 4 && m_state == 4)
        m_state = 1;
}

int eurus_station::wep_result(u64 addr, u64 size, u64 *out)
{
    if (size != 66)
        return -17;
    lpar_page m;
    u8 *p = m.map(addr);
    if (p == 0)
        return -17;
    u8 *b = m_buf;
    if (b[12] == 0) {
        p[1] = 0;
        p[0] = 0;
    } else if (b[12] == 1) {
        if (b[13] == 1) {
            p[1] = 1;
            p[0] = 0;
        } else {
            *(u16 *)p = 2;
        }
    }
    __builtin_memcpy(p + 2, b + 16, 16);
    __builtin_memcpy(p + 18, b + 32, 16);
    __builtin_memcpy(p + 34, b + 48, 16);
    __builtin_memcpy(p + 50, b + 64, 16);
    *out = 66;
    return 0;
}

struct scan_entry {
    u16 size;
    u16 quality;
    u8 channel[2];
    u8 beacon[2];
    u8 capability[2];
    u16 security;
    u8 bssid[8];
    u8 essid[32];
    u8 rates[16];
    u8 ext_rates[16];
    u8 pad84[16];
};

static inline u16 rssi_quality(u8 rssi)
{
    u16 q = 1;
    if (rssi <= 89) {
        q = 100;
        if (rssi > 50)
            q = 100 * (90 - rssi) / 40;
    }
    return q;
}

int eurus_station::scan_result(u64 addr, u64 size, u64 *out)
{
    lpar_page m;
    u8 *p = m.map(addr);
    if (p == 0)
        return -17;
    *out = 0;
    for (u32 i = 0; m_bss[i].m_ready; ) {
        eurus_bss *n = &m_bss[i];
        u8 *ie;
        u64 len = 0;
        ie = 0;
        n->get_ies(&ie, &len);
        if (ie == 0 || len == 0)
            len = 0;
        if (len + 100 + *out > size)
            return -2;
        if (len != 0)
            memcpy_stub(p + 100, ie, len);
        scan_entry *e = (scan_entry *)p;
        e->size = len + 100;
        e->quality = rssi_quality(n->m_rec[8]);
        u8 *ds;
        u64 dslen, pos = 0;
        e->channel[1] = n->next_ie(3, &ds, &dslen, &pos) == 0 ? ds[0] : 0;
        e->channel[0] = 0;
        e->beacon[1] = n->m_rec[18];
        e->beacon[0] = n->m_rec[17];
        e->capability[1] = n->m_rec[20];
        e->capability[0] = n->m_rec[19];
        e->security = n->security();
        u8 *r = n->m_rec + 2;
        u64 bssid = (u64)r[0] << 56 | (u64)r[1] << 48 | (u64)r[2] << 40 | (u64)r[3] << 32
                  | (u64)r[4] << 24 | (u64)r[5] << 16;
        bssid >>= 16;
        for (int j = 0; j < 8; j++)
            e->bssid[j] = bssid >> (56 - 8 * j);
        for (int j = 0; j < 32; j++)
            e->essid[j] = 0;
        u8 *rates = 0;
        u64 n1 = 0, at = 0;
        for (int j = 0; j < 16; j++)
            e->rates[j] = 0;
        if (n->next_ie(1, &rates, &n1, &at) == 0)
            n->copy_rates(rates, n1, e->rates);
        rates = 0;
        at = 0;
        n1 = 0;
        for (int j = 0; j < 16; j++)
            e->ext_rates[j] = 0;
        if (n->next_ie(50, &rates, &at, &n1) == 0)
            n->copy_rates(rates, at, e->ext_rates);
        u64 from = 0;
        if (n->next_ie(0, &ie, &len, &from) == 0)
            memcpy_stub(e->essid, ie, len);
        i++;
        *out += p[1] | (u64)p[0] << 8;
        if (i == 16)
            break;
        p += bswap16(e->size);
    }
    return 0;
}

struct common_cfg {
    u8 index[2];
    u8 bss_type[2];
    u8 auth[2];
    u8 mode[2];
};

int eurus_station::set_common(u64 addr, u64 size, u64 *tag)
{
    if (size != 8)
        return -17;
    lpar_page m;
    const u8 *p = m.map(addr);
    if (p == 0)
        return -17;
    u64 i = be16(p);
    eurus_bss *n;
    if (i > 15 || !m_bss[i].m_ready || (n = &m_bss[i]) == 0)
        return -6;
    u8 *b = m_buf;
    for (int j = 0; j < 24; j++)
        b[j] = 0;
    if (be16(p + 2) != 0 || (n->m_rec[20] & 2) != 0)
        return -17;
    b[12] = 0;
    if (be16(p + 4) > 1)
        return -17;
    b[13] = p[5];
    u64 mode = be16(p + 6);
    if (mode == 1 || mode == 2)
        b[14] = p[7];
    else if (mode == 0)
        b[14] = 0;
    else
        return -17;
    for (int j = 0; j < 6; j++)
        b[16 + j] = n->m_rec[2 + j];
    u8 *bs = (u8 *)&m_bssid;
    for (int j = 0; j < 6; j++)
        bs[j] = n->m_rec[2 + j];
    m_bssid >>= 16;
    *(u16 *)(b + 22) = bswap16(bswap16(*(u16 *)(n->m_rec + 19)) & 0xFDFF);
    u8 *ie = 0;
    u64 len = 0;
    u16 total;
    if (n->find_element(3, &ie, &len) != 0 || (u64)m_buf + 1536 <= (u64)(b + 24 + len)) {
        total = 24;
    } else {
        memcpy_stub(b + 24, ie, len);
        u8 *at = b + 24 + len;
        u64 sum = len;
        ie = 0;
        len = 0;
        total = sum + 24;
        if (n->find_element(0, &ie, &len) == 0 && (u64)m_buf + 1536 > (u64)(at + len)) {
            memcpy_stub(at, ie, len);
            at += len;
            sum += len;
            ie = 0;
            len = 0;
            total = sum + 24;
            if (n->find_element(1, &ie, &len) == 0 && (u64)m_buf + 1536 > (u64)(at + len)) {
                memcpy_stub(at, ie, len);
                at += len;
                sum += len;
                ie = 0;
                len = 0;
                total = sum + 24;
                if (n->find_element(50, &ie, &len) == 0 && (u64)m_buf + 1536 > (u64)(at + len)) {
                    memcpy_stub(at, ie, len);
                    total = sum + len + 24;
                }
            }
        }
    }
    u64 t = ++m_tag;
    if (t == 0) {
        t = 1;
        m_tag = 1;
    }
    *tag = t;
    m_state = 2;
    m_command = 0x1005;
    m_status = 0;
    m_current = i;
    return g_eurus_cmd->send(0x1005, m_buf, total);
}

int eurus_station::start_scan(u64 addr, u64 size, u64 *tag)
{
    u8 essid[32];
    u64 n = 0;
    if (size != 32) {
        if (addr != 0 || size != 0)
            return -17;
    } else {
        lpar_page m;
        const u8 *p = m.map(addr);
        if (p == 0)
            return -17;
        for (int i = 0; i < 32; i++)
            essid[i] = 0;
        for (n = 0; n < 32; n++) {
            if (p[n] == 0)
                break;
            essid[n] = p[n];
        }
    }
    u8 *b = m_buf;
    b[12] = 0;
    b[13] = 1;
    b[14] = 0;
    b[15] = 0;
    for (int i = 0; i < 6; i++)
        ((u16 *)b)[i] = 0;
    ((u16 *)b)[8] = 0;
    ((u16 *)b)[9] = 0;
    ((u16 *)b)[10] = 0;
    u8 *ch = b + 22;
    u64 channels = g_eurus->m_mac;
    u32 mask;
    u64 off = 0, len = 0;
    if (channels == (u64)-1) {
        mask = 0x7FF;
        ch[0] = 3;
        ch[1] = 0;
    } else {
        mask = channels >> 48;
        ch[0] = 3;
        ch[1] = 0;
    }
    if (mask != 0) {
        len = ch[1];
        u8 c = 1;
        for (int i = 0; i < 14; i++) {
            if (mask & 1) {
                ch[2 + off] = c;
                off++;
                len++;
                ch[1] = len;
            }
            c++;
            mask >>= 1;
            if (mask == 0)
                break;
        }
    }
    u64 total = len + 2;
    if (n != 0) {
        u8 *e = ch + off + 2;
        e[0] = 0;
        e[1] = n;
        memcpy_stub(ch + off + 4, essid, n);
        total += e[1] + 2;
    }
    eurus_cmd *c = g_eurus_cmd;
    eurus_request *r;
    {
        spin_lock::lock g(&c->m_lock);
        r = new (g_eurus_nothrow) scan_request();
    }
    int rc = c->submit(r);
    if (rc == 0) {
        u64 t = ++m_tag;
        if (t == 0) {
            t = 1;
            m_tag = 1;
        }
        *tag = t;
        m_state = 2;
        m_command = 0x1035;
        m_status = 0;
        m_current = 16;
        rc = c->send(0x1035, m_buf, (u16)(total + 22));
    }
    return rc;
}

int eurus_station::wpa_result(u64 addr, u64 size, u64 *out)
{
    if (size != 68)
        return -17;
    lpar_page m;
    u8 *p = m.map(addr);
    if (p == 0)
        return -17;
    u8 *b = m_buf;
    if (b[13] == 0) {
        bool group = lv1_memeq(b + 83, wpa_ccmp, 4);
        if (lv1_memeq(b + 79, wpa_ccmp, 4))
            *(u16 *)p = 2;
        else if (group)
            *(u16 *)p = 16;
        else {
            p[0] = 0;
            p[1] = 1;
        }
    } else if (b[13] == 1) {
        bool group = lv1_memeq(b + 83, rsn_ccmp, 4);
        if (lv1_memeq(b + 79, rsn_ccmp, 4))
            *(u16 *)p = 8;
        else if (group)
            *(u16 *)p = 32;
        else {
            p[0] = 0;
            p[1] = 4;
        }
    } else {
        p[1] = 0;
        p[0] = 0;
    }
    if (b[14] == 0) {
        p[3] = 0;
        p[2] = 0;
    } else if (b[14] == 1) {
        p[3] = 1;
        p[2] = 0;
    }
    __builtin_memcpy(p + 4, b + 15, 64);
    *out = 68;
    return 0;
}

int eurus_station::set_wpa(u64 addr, u64 size, u64 *tag)
{
    if (size != 68)
        return -17;
    lpar_page m;
    const u8 *p = m.map(addr);
    if (p == 0)
        return -17;
    u8 *b = m_buf;
    memset_stub(b, 0, 91);
    const u8 *group, *pairwise, *other;
    switch (be16(p)) {
    case 1:
        group = wpa_tkip; pairwise = wpa_tkip; other = wpa_tkip_group; b[13] = 0;
        break;
    case 2:
        group = wpa_ccmp; pairwise = wpa_ccmp; other = wpa_tkip_group; b[13] = 0;
        break;
    case 4:
        group = rsn_tkip; pairwise = rsn_tkip; other = rsn_tkip_group; b[13] = 1;
        break;
    case 8:
        group = rsn_ccmp; pairwise = rsn_ccmp; other = rsn_tkip_group; b[13] = 1;
        break;
    case 16:
        group = wpa_ccmp; pairwise = wpa_tkip; other = wpa_tkip_group; b[13] = 0;
        break;
    case 32:
        group = rsn_ccmp; pairwise = rsn_tkip; other = rsn_tkip_group; b[13] = 1;
        break;
    default:
        return -17;
    }
    u64 psk = be16(p + 2);
    if (psk == 0) {
        if (!m_common_set)
            return -16;
    } else if (psk != 1) {
        return -17;
    }
    b[14] = psk;
    b[12] = 1;
    __builtin_memcpy(b + 15, p + 4, 64);
    for (int i = 0; i < 4; i++)
        b[83 + i] = group[i];
    for (int i = 0; i < 4; i++)
        b[79 + i] = pairwise[i];
    for (int i = 0; i < 4; i++)
        b[87 + i] = other[i];
    return issue(0x1019, 91, tag);
}

int eurus_station::set_wep(u64 addr, u64 size, u64 *tag)
{
    if (size != 66)
        return -17;
    lpar_page m;
    const u8 *p = m.map(addr);
    if (p == 0)
        return -17;
    u8 *b = m_buf;
    memset_stub(b, 0, 80);
    u64 kind = be16(p);
    if (kind == 1) {
        b[12] = 1;
        b[13] = 1;
        __builtin_memcpy(b + 16, p + 2, 5);
        __builtin_memcpy(b + 32, p + 18, 5);
        __builtin_memcpy(b + 48, p + 34, 5);
        __builtin_memcpy(b + 64, p + 50, 5);
    } else if (kind == 2) {
        b[13] = 2;
        b[12] = 1;
        __builtin_memcpy(b + 16, p + 2, 13);
        __builtin_memcpy(b + 32, p + 18, 13);
        __builtin_memcpy(b + 48, p + 34, 13);
        __builtin_memcpy(b + 64, p + 50, 13);
    } else if (kind == 0) {
        b[12] = 0;
    } else {
        return -17;
    }
    return issue(0x1015, 80, tag);
}

int eurus_station::control(u64 op, u64 a, u64 b, u64 *tag)
{
    spin_lock::lock g(&m_lock);
    if (!m_up)
        return -16;
    if (m_state != 1)
        return -9;
    switch (op) {
    case 1:
        return associate(a, b, tag);
    case 2:
        if (a != 0)
            return -17;
        if (b != 0)
            return -17;
        for (int i = 0; i < 13; i++)
            m_buf[i] = 0;
        return issue(0x1037, 13, tag);
    case 3:
        return start_scan(a, b, tag);
    case 4:
        memset_stub(m_buf, 0, 1468);
        return issue(0x1033, 1468, tag);
    case 5:
        return set_common(a, b, tag);
    case 6:
        if (!m_common_set)
            return -16;
        if (a != 0)
            return -17;
        if (b != 0)
            return -17;
        for (int i = 0; i < 24; i++)
            m_buf[i] = 0;
        return issue(0x1003, 1456, tag);
    case 7:
        return set_wep(a, b, tag);
    case 8:
        if (!m_wep_set)
            return -16;
        if (a != 0)
            return -17;
        if (b != 0)
            return -17;
        memset_stub(m_buf, 0, 80);
        return issue(0x1013, 80, tag);
    case 9:
        return set_wpa(a, b, tag);
    case 10:
        if (!m_wpa_set)
            return -16;
        if (a != 0)
            return -17;
        if (b != 0)
            return -17;
        memset_stub(m_buf, 0, 91);
        return issue(0x1017, 91, tag);
    case 11: {
        if (a != 0)
            return -17;
        if (b != 0)
            return -17;
        if (m_bssid == 0)
            return -6;
        u8 *p = m_buf;
        for (int i = 0; i < 12; i++)
            p[i] = 0;
        p[15] = 0;
        for (int i = 17; i < 23; i++)
            p[i] = 0;
        p[12] = 0;
        p[13] = 0;
        p[14] = 0;
        u64 bssid = m_bssid << 16;
        u8 *s = (u8 *)&bssid;
        __builtin_memcpy(p + 16, s, 6);
        return issue(0x103D, 23, tag);
    }
    default:
        return -17;
    }
}

int eurus_station::get_result(u64 tag, u64 addr, u64 size, u64 *status, u64 *out)
{
    spin_lock::lock g(&m_lock);
    if (!m_up)
        return -16;
    if (m_state == 0 || m_state == 2)
        return -9;
    if (m_tag == 0)
        return -10;
    if (m_tag != tag)
        return -17;
    int rc;
    switch (m_command) {
    case 0x1018:
        rc = wpa_result(addr, size, out);
        break;
    case 0x1034:
        if (m_length <= 0x5FF) {
            memcpy_stub(m_scan, m_buf, m_length);
            for (int i = 0; i < 16; i++)
                m_bss[i].clear();
            u8 *s = m_scan;
            if (s[12] != 0) {
                u8 *r = s + 13;
                u32 i = 0;
                do {
                    m_bss[i].set(r);
                    r += be16(m_bss[i].m_rec) + 2;
                    i++;
                } while (s[12] > i);
            }
        }
        rc = scan_result(addr, size, out);
        break;
    case 0x103E: {
        if (size != 2)
            return -17;
        lpar_page m;
        u8 *p = m.map(addr);
        if (p == 0) {
            rc = -17;
            break;
        }
        p[0] = rssi_quality(m_buf[22]) >> 8;
        rc = 0;
        *out = 2;
        break;
    }
    case 0x1004: {
        if (size != 8)
            return -17;
        lpar_page m;
        u8 *p = m.map(addr);
        if (p == 0) {
            rc = -17;
            break;
        }
        *(u16 *)p = m_current;
        u8 *b = m_buf;
        p[2] = 0;
        p[3] = 0;
        if (b[13] == 0) {
            p[5] = 0;
            p[4] = 0;
        } else if (b[13] == 1) {
            p[4] = 0;
            p[5] = 1;
        }
        if (b[14] == 1 || b[14] == 2)
            *(u16 *)(p + 6) = b[14];
        else if (b[14] == 0) {
            p[7] = 0;
            p[6] = 0;
        }
        rc = 0;
        *out = 8;
        break;
    }
    case 0x1014:
        rc = wep_result(addr, size, out);
        break;
    default:
        rc = 0;
        break;
    }
    if (rc != 0)
        return rc;
    if (m_status == 1) {
        switch (m_command) {
        case 0x1016: m_wep_set = true; break;
        case 0x101A: m_wpa_set = true; break;
        case 0x1006: m_common_set = true; break;
        }
        *status = 0;
    } else {
        *status = m_status;
    }
    if (m_state != 4)
        m_state = 1;
    m_length = 0;
    m_tag = 0;
    m_command = 0;
    m_status = 0;
    return 0;
}

eurus_cmd_frame::eurus_cmd_frame(eurus_buffer *b) : m_frame((u8 *)b->m_data)
{
}

struct eurus_snap { u8 bytes[8]; };
struct eurus_cmd_kind { u8 bytes[4]; };
struct eurus_cmd_seq {
    u16 type;
    u16 reserved;
    u16 seq;
} __attribute__((packed));
struct eurus_cmd_body {
    u16 command;
    u32 status;
    u16 size;
    u32 reserved;
} __attribute__((packed));
struct eurus_cmd_header {
    eurus_snap snap;
    eurus_cmd_kind kind;
    eurus_cmd_seq seq;
    u8 reserved[14];
    eurus_cmd_body body;
    u8 data[];
} __attribute__((packed));
struct eurus_eth_tag {
    u16 tpid;
    u16 tci;
    u16 type;
} __attribute__((packed, may_alias));
struct eurus_eth_type {
    u16 type;
} __attribute__((packed, may_alias));

static const u8 eurus_snap_bytes[8] = { 0xAA, 0xAA, 0x03, 0x00, 0x04, 0x1F, 0x00, 0x00 };
static const u8 eurus_cmd_kind_bytes[4] = { 0x01, 0x01, 0x06, 0x00 };

eurus_cmd_frame::eurus_cmd_frame(eurus_buffer *b, u16 command, const u8 *data, u16 len)
    : m_frame((u8 *)b->m_data)
{
    u16 n = len - 12;
    memset_stub(m_frame, 0, 58);
    eurus_cmd_header *h = (eurus_cmd_header *)(g_eurus_vlan ? m_frame + 18 : m_frame + 14);
    __builtin_memcpy((u8 *)h, eurus_snap_bytes, 8);
    __builtin_memcpy(&h->kind, eurus_cmd_kind_bytes, 4);
    eurus_cmd_seq *seq = &h->seq;
    seq->type = bswap16(1);
    seq->seq = bswap16(++g_eurus_cmd_seq);
    eurus_cmd_body *body = &h->body;
    body->command = bswap16(command);
    body->status = 0;
    body->reserved = 0;
    memcpy_stub(h->data, data + 12, n);
    body->size = bswap16(n);
    eurus_put_src(b, g_eurus_dma->m_chip_mac);
    eurus_put_dst(b, g_eurus_dma->m_port->m_mac);
    if (g_eurus_vlan) {
        ((eurus_eth_tag *)((u8 *)b->m_data + 12))->tpid = 0x8100;
        ((eurus_eth_tag *)((u8 *)b->m_data + 12))->tci = 0x0125;
        ((eurus_eth_tag *)((u8 *)b->m_data + 12))->type = n + 44;
        b->m_cur = n + b->m_cur + 62;
    } else {
        ((eurus_eth_type *)((u8 *)b->m_data + 12))->type = n + 44;
        b->m_cur = n + b->m_cur + 58;
    }
}

eurus_station::eurus_station(int *status)
    : m_state(0), m_buf(0), m_ring_mem(0), m_scan(0), m_tag(0), m_command(0),
      m_bssid(0), m_current(16), m_up(false), m_wep_set(false), m_wpa_set(false),
      m_common_set(false)
{
    u8 *mem = (u8 *)*(u64 *)((char *)g_eurus_buffer_pool + 64);
    if (mem == 0) {
        *status = -2;
        return;
    }
    m_scan = mem + 1536;
    *status = 0;
    m_buf = mem;
    m_ring_mem = (u32 *)(mem + 3072);
}

#include "unit_counter.h"
static iosys_unit s_iosys_unit;
