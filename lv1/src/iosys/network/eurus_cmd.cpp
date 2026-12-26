#define GELIC_INIT
#define EURUS_SLOTS_VOLATILE
#define SPIN_LOCK_LATE_LOCK
#include "gelic.h"
#include "eurus_request.h"
#include "unit_counter.h"

static iosys_unit s_iosys_unit;

class cmd_lock : public spin_lock::lock {
public:
    cmd_lock(spin_lock *l)
    {
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        __asm__("" : : "m"(*this));
        m_msr = msr;
    retry:
        if (__builtin_expect(spin_lock::disable_and_swap(&l->m_word) != 0, 0)) {
            __asm__ volatile("mtmsrd %0,1" : : "r"(m_msr));
            __asm__ volatile("mr 1,1");
            while (__builtin_expect(l->m_word != 0, 0))
                ;
            __asm__ volatile("mr 2,2");
            goto retry;
        }
        __asm__ volatile("" : : : "memory");
        m_held = true;
        m_lock = l;
    }
};

class next_lock : public spin_lock::lock {
public:
    next_lock(spin_lock *l)
    {
        m_lock = l;
        m_msr = 0;
        m_held = true;
        u64 msr;
        __asm__ volatile("mfmsr %0" : "=r"(msr));
        __asm__("" : : "m"(*this));
        m_msr = msr;
        acquire_internal();
    }
};

static inline int start_or_queue(eurus_cmd *q, eurus_request *r)
{
    spin_lock::lock g(&q->m_lock);
    eurus_request *c = q->m_current;
    if (c == 0)
        q->m_current = r;
    else if (c != r) {
        r->m_queued = true;
        return 0;
    }
    int rc;
    do
        rc = r->start();
    while (rc == -16);
    return rc;
}

int eurus_cmd::submit(eurus_request *r)
{
    spin_lock::lock g(&m_lock);
    eurus_request *c = m_current;
    if (c == 0)
        m_current = r;
    else if (c != r) {
        r->m_queued = true;
        return 0;
    }
    c = m_current;
    int rc;
    do
        rc = c->start();
    while (rc == -16);
    return rc;
}

void eurus_cmd::reset_ring()
{
    m_ring->reset();
}

void eurus_cmd::clear()
{
    eurus_ring *r = m_ring;
    m_buffer = 0;
    m_size = 0;
    if (r != 0)
        r->reset();
}

static inline int post_up(eurus_ring *r)
{
    u32 e[5];
    e[3] = 0;
    e[0] = le32(0x80000000);
    e[1] = le32(1);
    return r->push((const u8 *)e);
}

int eurus_cmd::set_ring(u64 mem, u64 size)
{
    m_size = size;
    m_buffer = mem;
    int rc = m_ring->init((u32 *)(mem + 2048), 2048);
    if (rc != 0 || m_state != 1)
        return rc;
    return post_up(m_ring);
}

int eurus_cmd::pop_event(u32 *kind, u32 *value, u64 *more)
{
    u8 e[64];
    int rc = m_ring->pop(e);
    if (rc == 0) {
        u64 h = *(u64 *)e;
        *more = 0;
        *kind = le32(h >> 32);
        *value = le32(h);
    }
    return rc;
}

int eurus_cmd::init_ring(u32 *mem, u64 size)
{
    m_ring->init(mem, size);
    if (m_state == 1)
        post_up(m_ring);
    return 0;
}

eurus_cmd::~eurus_cmd()
{
}

inline void eurus_cmd_next(eurus_cmd *c)
{
    next_lock g(&c->m_lock);
    if (c->m_current != 0)
        delete c->m_current;
    c->m_current = 0;
    for (u32 i = 0; i < 4; i++) {
        if (!c->m_slots[i].m_free && c->m_slots[i].m_request->m_queued) {
            c->m_current = c->m_slots[i].m_request;
            int rc;
            do
                rc = c->m_slots[i].m_request->start();
            while (rc == -16);
            break;
        }
    }
}

void eurus_cmd::on_answer(eurus_cmd_frame *f)
{
    if (m_current == 0)
        return;
    g_gelic_irq->set_timer(g_eurus_dma);
    int rc = m_current->answer(f);
    switch (rc) {
    case 0:
        if (m_state == 0) {
            eurus_ring *r = m_ring;
            m_state = 1;
            if (r != 0 && post_up(r) == 0)
                g_gelic_irq->m_extra |= 0x40000000UL;
            g_eurus_scan->reset();
        }
        eurus_cmd_next(this);
        break;
    case 1:
        eurus_cmd_next(this);
        break;
    }
}

int eurus_cmd::set_mode(u64 mode, u64 arg)
{
    if (m_state != 1 || mode_request::claim_one() != 0)
        return -9;
    eurus_request *r;
    {
        cmd_lock g(&m_lock);
        r = new (g_eurus_nothrow) mode_request(mode, arg);
    }
    return start_or_queue(this, r);
}

int eurus_cmd::set_port(u32 port, u64 mode)
{
    if (mode == 0) {
        u64 f = g_net_state->m_flags;
        if ((f & 4) || (f & 8))
            return 0;
    }
    if (m_state != 1 || port_request::claim_one() != 0)
        return -9;
    eurus_request *r;
    {
        cmd_lock g(&m_lock);
        r = new (g_eurus_nothrow) port_request(port, mode);
    }
    return start_or_queue(this, r);
}

int eurus_cmd::send(u16 command, const u8 *data, u16 len)
{
    if (m_state != 1 || cmd_request::claim_one() != 0)
        return -9;
    eurus_request *r;
    {
        cmd_lock g(&m_lock);
        r = new (g_eurus_nothrow) cmd_request();
    }
    int rc = r->prepare(command, (u8 *)data, len);
    __asm__ volatile("lwsync" ::: "memory");
    if (rc == 0)
        rc = start_or_queue(this, r);
    return rc;
}

int eurus_cmd::send_raw(u16 command, u16 len)
{
    if (m_state != 1 || raw_request::claim_one() != 0)
        return -9;
    eurus_request *r;
    {
        cmd_lock g(&m_lock);
        r = new (g_eurus_nothrow) raw_request();
    }
    int rc = r->prepare(command, (u8 *)m_buffer, len);
    if (rc == 0)
        rc = start_or_queue(this, r);
    return rc;
}

void eurus_cmd::on_event(const u32 *e)
{
    const eurus_event_head *h = (const eurus_event_head *)e;
    switch (le32(h->kind)) {
    case 32:
    case 64:
    case 128:
    case 256:
        if (m_ring != 0 && m_ring->ready()) {
            m_ring->push((const u8 *)e);
            g_eurus_scan->on_event(e);
            g_gelic_irq->m_extra |= 0x40000000UL;
        }
        break;
    case 512:
        bool phy = le32(h->value) == 4;
        bool update = phy;
        if (update)
            g_net_controller->phy_update(le16(h->port), le16(h->status), le16(h->aux));
        break;
    case 1024:
        if (le32(h->value) == 1 && m_state == 0) {
            eurus_request *r;
            {
                cmd_lock g(&m_lock);
                r = new (g_eurus_nothrow) init_request();
            }
            start_or_queue(this, r);
        }
        break;
    }
}

static const u8 eurus_answer_snap[8] = { 0xAA, 0xAA, 0x03, 0x00, 0x04, 0x1F, 0x00, 0x00 };

void eurus_cmd::deliver(eurus_buffer *b)
{
    eurus_cmd_frame f(b);
    const u8 *p = f.m_frame + 14;
    const u8 *s = eurus_answer_snap;
    for (int i = 0; i < 8; i++) {
        u8 c = *p++;
        if (c != *s++)
            return;
    }
    switch (f.m_frame[24]) {
    case 6:
        on_answer(&f);
        break;
    case 8:
        for (u8 i = 0; i < f.m_frame[25]; i++) {
            const eurus_event *ev = (const eurus_event *)(f.m_frame + 26);
            on_event((const u32 *)&ev[i]);
        }
        break;
    }
}

eurus_cmd::eurus_cmd(int *status) : m_state(0), m_ring(0), m_current(0)
{
    eurus_ring *r = new (std::nothrow) eurus_ring;
    m_ring = r;
    if (r != 0) {
        for (u32 i = 0; i < 4; i++) {
            m_slots[i].m_request = (eurus_request *)std::malloc(80);
            if (m_slots[i].m_request == 0)
                goto fail;
            m_slots[i].m_free = true;
        }
        *status = 0;
        return;
    }
fail:
    *status = -2;
}
