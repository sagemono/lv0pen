#include "hvcall.h"
#include "event_port.h"
#include "logical_console.h"

class dbgcard_link;
dbgcard_link *find_dbgcard_link(u64 lpar);
int dbgcard_link_set(dbgcard_link *l, u64 a, u64 b, bool two, u64 v, bool nowait);
int dbgcard_link_get(dbgcard_link *l, u64 a, u64 b, bool two, u64 what, u64 *v,
                     bool nowait);
int dbgcard_link_transfer_out(dbgcard_link *l, u64 a, u64 b, bool two, u64 addr, u64 buf,
                              u64 size, u64 *done, bool nowait);
int dbgcard_link_transfer_in(dbgcard_link *l, u64 a, u64 b, bool two, u64 addr, u64 buf,
                             u64 size, u64 *done, bool nowait);
int dbgcard_link_receive(dbgcard_link *l, u64 a, u64 b, u64 c);

#define DBGCARD_ADDRESS_LIMIT   0x10000000000UL

static unsigned char s_dgbe;

static inline u64 caller_link(u64 kind, dbgcard_link **l)
{
    switch (kind) {
    case 1:
        *l = find_dbgcard_link(t_partition->m_entry.m_id);
        if (*l == 0)
            return LV1_RESOURCE_SHORTAGE;
        return 0;
    default:
        return LV1_STATUS(1, -8);
    }
}

__attribute__((used)) inline long dbgcard_check_args(u64 a, u64 b, int two, u64 addr, u64 size)
{
    if (two != 0) {
        if (b == 0)
            return LV1_NO_ENTRY;
    } else if (a == 0)
        return LV1_NO_ENTRY;
    if (addr > DBGCARD_ADDRESS_LIMIT)
        return LV1_ILLEGAL_PARAMETER_VALUE;
    if (size > DBGCARD_ADDRESS_LIMIT)
        return LV1_ILLEGAL_PARAMETER_VALUE;
    if (addr + size > DBGCARD_ADDRESS_LIMIT)
        return LV1_ILLEGAL_PARAMETER_VALUE;
    return 0;
}

void lv1_construct_logical_console(hvcall_frame *f);
void lv1_destruct_logical_console(hvcall_frame *f);
void lv1_write_logical_console(hvcall_frame *f);
void lv1_read_logical_console(hvcall_frame *f);
void lv1_flush_logical_console(hvcall_frame *f);
void lv1_send_logical_console(hvcall_frame *f);
void lv1_dbgcard_110(hvcall_frame *f);
void lv1_dbgcard_111(hvcall_frame *f);
void lv1_dbgcard_112(hvcall_frame *f);
void lv1_dbgcard_124(hvcall_frame *f);
void lv1_dbgcard_125(hvcall_frame *f);
void lv1_dbgcard_126(hvcall_frame *f);
void lv1_dbgcard_135(hvcall_frame *f);
void lv1_dbgcard_136(hvcall_frame *f);

static hvcall_entry s_hvcalls[] = {
    { 105, lv1_construct_logical_console },
    { 106, lv1_destruct_logical_console },
    { 107, lv1_write_logical_console },
    { 108, lv1_read_logical_console },
    { 109, lv1_flush_logical_console },
    { 231, lv1_send_logical_console },
    { 110, lv1_dbgcard_110 },
    { 111, lv1_dbgcard_111 },
    { 112, lv1_dbgcard_112 },
    { 124, lv1_dbgcard_124 },
    { 125, lv1_dbgcard_125 },
    { 126, lv1_dbgcard_126 },
    { 135, lv1_dbgcard_135 },
    { 136, lv1_dbgcard_136 },
};

void register_dbgcard_hvcalls()
{
    register_hvcalls(14, s_hvcalls);
}

u64 dbgcard_set(u64 kind, u64 a, u64 b, bool two, u64 v)
{
    u64 rc = dbgcard_check_args(a, b, two, v, 0);
    if (rc != 0)
        return rc;
    dbgcard_link *l;
    rc = caller_link(kind, &l);
    if (rc != 0)
        return rc;
    return (u32)dbgcard_link_set(l, a, b, two, v, false);
}

u64 dbgcard_get(u64 kind, u64 a, u64 b, bool two, u64 what, u64 *v)
{
    u64 rc = dbgcard_check_args(a, b, two, 0, 0);
    if (rc != 0)
        return rc;
    dbgcard_link *l;
    rc = caller_link(kind, &l);
    if (rc != 0)
        return rc;
    return (u32)dbgcard_link_get(l, a, b, two, what, v, false);
}

u64 dbgcard_transfer_out(u64 kind, u64 a, u64 b, bool two, u64 addr, u64 buf, u64 size,
                         u64 *done)
{
    u64 rc = dbgcard_check_args(a, b, two, addr, size);
    if (rc != 0)
        return rc;
    dbgcard_link *l;
    rc = caller_link(kind, &l);
    if (rc != 0)
        return rc;
    return (u32)dbgcard_link_transfer_out(l, a, b, two, addr, buf, size, done, false);
}

u64 dbgcard_transfer_in(u64 kind, u64 a, u64 b, bool two, u64 addr, u64 buf, u64 size,
                        u64 *done)
{
    u64 rc = dbgcard_check_args(a, b, two, addr, size);
    if (rc != 0)
        return rc;
    dbgcard_link *l;
    rc = caller_link(kind, &l);
    if (rc != 0)
        return rc;
    return (u32)dbgcard_link_transfer_in(l, a, b, two, addr, buf, size, done, false);
}

static inline logical_console *caller_console(u64 id)
{
    logical_console *c = get_logical_console_table()->find(t_partition->m_entry.m_id, id);
    if (c == 0 || !c->m_open)
        return 0;
    return c;
}

static inline bool console_id_valid(u64 id)
{
    return get_logical_console_table()->allow_large_id() || id - 1 <= 0xFFE;
}

u64 lc_transmit(u64 id, bool all)
{
    if (!console_id_valid(id))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER_VALUE);
    logical_console *c = caller_console(id);
    if (c == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return (u32)c->transmit(all);
}

u64 lc_read(u64 id, u64 *n, void *buf)
{
    if (!console_id_valid(id))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER_VALUE);
    logical_console *c = caller_console(id);
    if (c == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    int rc = c->read(32, buf, n);
    if (rc == LV1_EMPTY)
        return LV1_STATUS(1, LV1_EMPTY);
    return (u32)rc;
}

u64 lc_write(u64 id, u64 n, const void *data, u64 *done)
{
    if (!console_id_valid(id))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER_VALUE);
    if (n > 32)
        return LV1_STATUS(2, LV1_ILLEGAL_PARAMETER_VALUE);
    logical_console *c = caller_console(id);
    if (c == 0)
        return LV1_STATUS(1, LV1_NO_ENTRY);
    return (u32)c->write(n, data, done);
}

u64 lc_destroy(u64 id)
{
    if (!console_id_valid(id))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER_VALUE);
    return get_logical_console_table()->destroy(t_partition->m_entry.m_id, id);
}

u64 lc_construct(u64 id, u64 port, u64 flags, u64 out_size, u64 in_size, u64 out_outlet,
                 u64 in_outlet)
{
    if (!console_id_valid(id))
        return LV1_STATUS(1, LV1_ILLEGAL_PARAMETER_VALUE);
    logical_console *c;
    return get_logical_console_table()->construct(t_partition->m_entry.m_id, id, port, flags,
                                                  out_size, in_size, out_outlet, in_outlet, &c);
}

u64 dbgcard_receive(u64 kind, u64 a, u64 b, u64 c)
{
    dbgcard_link *l;
    u64 rc = caller_link(kind, &l);
    if (rc != 0)
        return rc;
    return (u32)dbgcard_link_receive(l, a, b, c);
}

void lv1_dbgcard_136(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 a3 = f->in[3];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_set(a0, a1, a2, 1, a3);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_construct_logical_console(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 a3 = f->in[3];
    u64 a4 = f->in[4];
    u64 a5 = f->in[5];
    u64 a6 = f->in[6];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = lc_construct(a0, a1, a2, a3, a4, a5,
                                 a6);
    else
        *status = 0;
}

void lv1_dbgcard_125(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 a3 = f->in[3];
    u64 a4 = f->in[4];
    u64 a5 = f->in[5];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_transfer_out(a0, a1, a2, 1, a3, a4,
                                         a5, &f->out[1]);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_dbgcard_124(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 a3 = f->in[3];
    u64 a4 = f->in[4];
    u64 a5 = f->in[5];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_transfer_in(a0, a1, a2, 1, a3, a4,
                                        a5, &f->out[1]);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_dbgcard_112(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_get(a0, a1, 0, 0, 3, &f->out[1]);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_dbgcard_111(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 a3 = f->in[3];
    u64 a4 = f->in[4];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_transfer_out(a0, a1, 0, 0, a2, a3,
                                         a4, &f->out[1]);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_dbgcard_135(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_get(a0, a1, a2, 1, 11, &f->out[1]);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_dbgcard_126(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_get(a0, a1, a2, 1, 3, &f->out[1]);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_write_logical_console(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 *status = &f->out[0];
    u64 *done = &f->out[1];
    if (dbgcard_dgbe(&s_dgbe))
        *status = lc_write(a0, a1, &f->in[2], done);
    else {
        *done = a1;
        *status = 0;
    }
}

void lv1_destruct_logical_console(hvcall_frame *f)
{
    u64 *status = &f->out[0];
    u64 a0 = f->in[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = lc_destroy(a0);
    else
        *status = 0;
}

void lv1_dbgcard_110(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 a1 = f->in[1];
    u64 a2 = f->in[2];
    u64 a3 = f->in[3];
    u64 a4 = f->in[4];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = dbgcard_transfer_in(a0, a1, 0, 0, a2, a3,
                                        a4, &f->out[1]);
    else
        *status = (u32)LV1_NOT_IMPLEMENTED;
}

void lv1_send_logical_console(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = lc_transmit(a0, false);
    else
        *status = 0;
}

void lv1_flush_logical_console(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 *status = &f->out[0];
    if (dbgcard_dgbe(&s_dgbe))
        *status = lc_transmit(a0, true);
    else
        *status = 0;
}

void lv1_read_logical_console(hvcall_frame *f)
{
    u64 a0 = f->in[0];
    u64 *status = &f->out[0];
    u64 *n = &f->out[1];
    if (dbgcard_dgbe(&s_dgbe))
        *status = lc_read(a0, n, &f->out[2]);
    else {
        *n = 0;
        *status = LV1_STATUS(1, LV1_EMPTY);
    }
}
