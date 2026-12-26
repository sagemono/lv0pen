#include "ux_fs.h"
#include "cellos_vat.h"
#include "ux_event_handler.h"
#include "console.h"
#include "loader_param.h"
#include "heap.h"
#include "ref.h"
#include "pmpi.h"

#define CP_FILE "../src/UX/file_system/cp/cp_file.cc"

void copy_to_io(u64 dst, u64 src, u64 n);
void copy_from_io(u64 dst, u64 src, u64 n);
long time_usec();
int ux_process_info(u64, u64 *cmd, u64 *arg, u64 *a0, u64 *a1, u64 *a2, u64 *a3, u64 *a4);

struct cp_header {
    u32 in_status;
    u32 m04;
    u32 out_addr;
    u32 in_length;
    u32 out_status;
    u32 in_addr;
    u32 m18;
    u32 out_length;
};

class cp_file_handler;

class cp_file : public fs_file {
public:
    cp_file(const char *name, u64 channel);
    virtual ~cp_file();
    virtual int open();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual bool readable();
    virtual bool writable();
    virtual bool has_exception();
    virtual int wait(select_waiter *w, int kind);
    virtual void wake(int kind);
    virtual void pread(void *buf, u64 offset, u64 size);

    void setup();

    u64 m_channel;
    cp_file_handler *m_handler;
    u64 m_out_mem;
    u64 m_in_mem;
    u64 m_out_buf;
    u64 m_in_buf;
    u64 m_out_io;
    u64 m_in_io;
    volatile u32 *m_regs;
    volatile cp_header *m_header;
    u8 m_through_io;
    select_waiter *m_waiter;
};

struct ux_loader_view {
    fs_node *file;
};

void cp_file::pread(void *, u64, u64)
{
}

bool cp_file::has_exception()
{
    return false;
}

int cp_file::wait(select_waiter *w, int)
{
    m_waiter = w;
    return w->sleep();
}

int cp_file::open()
{
    if (m_open_count != 0)
        return -31;
    return fs_file::open();
}

cp_file::~cp_file()
{
}

void cp_file::setup()
{
    int order = 64 - cntlzd_long(4095);
    u64 lpar = 0;
    if ((m_error = kernel_allocate_partition_memory(1, 4096, order, 0, 0, &m_out_mem, &lpar)) != 0)
        return;
    if ((m_error = kernel_lpar_translate(1, m_out_mem, &m_out_buf)) != 0)
        return;
    if ((m_error = kernel_allocate_partition_memory(1, 4096, order, 0, 0, &m_in_mem, &lpar)) != 0)
        return;
    if ((m_error = kernel_lpar_translate(1, m_in_mem, &m_in_buf)) != 0)
        return;
    if ((m_error = kernel_allocate_io_segment(0, 4096, 12, &m_out_io)) != 0)
        return;
    if ((m_error = kernel_allocate_io_segment(0, 4096, 12, &m_in_io)) != 0)
        return;
    if ((m_error = kernel_put_iopte(0, m_out_io, m_out_mem, 0, 0xE000000000000000UL)) != 0)
        return;
    if ((m_error = kernel_put_iopte(0, m_in_io, m_in_mem, 0, 0xE000000000000000UL)) != 0)
        return;
    u64 out = m_out_io;
    u64 in = m_in_io;
    out += 0x80000000UL;
    in += 0x80000000UL;
    m_header->out_addr = in;
    m_header->in_addr = out;
}

void cp_file::wake(int kind)
{
    if (m_waiter != 0) {
        m_waiter->notify(this, kind);
        m_waiter = 0;
    }
    m_regs[0] = 0x40000;
}

bool cp_file::readable()
{
    return (m_header->in_status & 0xC0000000) == 0x40000000;
}

bool cp_file::writable()
{
    return (m_header->out_status & 0xC0000000) == 0;
}

static void print_memory_statistics()
{
    stockpile *pool = cpu_page_pool(0);
    u64 used = pool->m_budget->used;
    u64 residual = pool->m_budget->residual;
    u64 free = pool->m_buffer.free_bytes();
    console_puts("lv1 stockpile: total = ");
    g_console.set_base(10);
    put_long(used + residual);
    console_puts(", used = ");
    g_console.set_base(10);
    put_long(used);
    console_puts(", residual = ");
    g_console.set_base(10);
    put_long(residual + free);
    console_puts("\n");
    reclaim_all();
    for (unsigned int cpu = 0; cpu < 2; cpu++) {
        u64 stats[2];
        cpu_heap(cpu)->statistics(stats);
        console_puts("lv1 heap ");
        g_console.set_base(10);
        put_long(cpu);
        console_puts(": managed = ");
        g_console.set_base(10);
        put_long(stats[0]);
        console_puts(", unused = ");
        g_console.set_base(10);
        put_long(stats[1]);
        console_puts("\n");
    }
    pool = t_page_pool;
    used = pool->m_budget->used;
    residual = pool->m_budget->residual;
    free = pool->m_buffer.free_bytes();
    console_puts("pme stockpile: total = ");
    g_console.set_base(10);
    put_long(used + residual);
    console_puts(", used = ");
    g_console.set_base(10);
    put_long(used);
    console_puts(", residual = ");
    g_console.set_base(10);
    put_long(residual + free);
    console_puts("\n");
    u64 managed = 0, unused = 0;
    kernel_heap_statistics(0, &managed, &unused);
    console_puts("pme heap: managed = ");
    g_console.set_base(10);
    put_long(managed);
    console_puts(", unused = ");
    g_console.set_base(10);
    put_long(unused);
    console_puts("\n");
    u64 cmd = 0, count = 0, live = 0;
    ux_process_info(0, &cmd, &count, &live, 0, 0, 0, 0);
    console_puts("proc num = ");
    g_console.set_base(10);
    put_long(count);
    console_puts("\n");
    for (u64 pid = 1; pid != 64; pid++) {
        if (!((u32)(live >> pid) & 1))
            continue;
        console_puts("==========\n");
        u64 p = pid;
        u64 st = 0, dyn = 1, mmap = 2, dyn_max = 3, mmap_max = 4;
        cmd = 2;
        ux_process_info(0, &cmd, &p, &st, &dyn, &mmap, &dyn_max, &mmap_max);
        console_puts("pid = ");
        g_console.set_base(10);
        put_long(p);
        console_puts("\n");
        console_puts("name = ");
        console_puts(((ux_loader_view *)Process::get(p)->m_loader)->file->m_name);
        console_puts("\n");
        console_puts("static pages = ");
        g_console.set_base(10);
        put_long(st);
        console_puts("\n");
        console_puts("dynamic pages = ");
        g_console.set_base(10);
        put_long(dyn);
        console_puts("\n");
        console_puts("mmap pages = ");
        g_console.set_base(10);
        put_long(mmap);
        console_puts("\n");
        console_puts("dynamic pages(max) = ");
        g_console.set_base(10);
        put_long(dyn_max);
        console_puts("\n");
        console_puts("mmap pages(max) = ");
        g_console.set_base(10);
        put_long(mmap_max);
        console_puts("\n");
    }
}

int cp_file::read(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 max = m_io_max;
    while (!readable()) {
        select_waiter *w = new (std::nothrow) select_waiter(
            reinterpret_cast<class PThread *>(current_pthread()));
        if (select_waiter_status(w) != 0)
            return -18;
        int r = wait(w, 0);
        if (w)
            delete w;
        if (r != 0) {
            m_waiter = 0;
            if (r != 2)
                UX_ERROR(CP_FILE, 311, "something happens during wait()\n");
            return -13;
        }
    }
    u64 len = m_header->in_length;
    if (max > size)
        max = size;
    if (max < len)
        return -11;
    u64 total = 0;
    u64 *k = 0;
    if (len != 0) {
        u64 page = g_page_size;
        u64 off = 0;
        for (;;) {
            k = (u64 *)p->translate(addr);
            u64 chunk = ((addr + page) & -page) - addr;
            if (k == 0) {
                if (off == 0)
                    return -256;
                total = off;
                break;
            }
            u64 end = chunk + off;
            if (len < end) {
                chunk = len - off;
                end = chunk + off;
            }
            if (m_through_io)
                copy_from_io((u64)k, off + m_in_buf, chunk);
            else
                memcpy_stub(k, (void *)(off + m_in_buf), chunk);
            addr += chunk;
            off = end;
            if (len <= end) {
                total = end;
                break;
            }
        }
    }
    m_header->in_status = 0;
    *done = total;
    m_regs[3] = 1;
    u64 counting = 0;
    loader_param_get(loader_params(), "pme.profile.counting", &counting);
    if (counting != 0 && (*k & ~0xFFUL) == 0x0020000821000000UL)
        print_memory_statistics();
    return 0;
}

int cp_file::write(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    u64 max = m_io_max;
    if (!writable())
        return -31;
    if (max > size)
        max = size;
    u64 off = 0;
    u64 total = 0;
    if (max != 0) {
        u64 page = g_page_size;
        for (;;) {
            u64 k = p->translate(addr);
            u64 chunk = ((addr + page) & -page) - addr;
            if (k == 0) {
                total = off;
                if (off == 0)
                    return -256;
                break;
            }
            u64 end = chunk + off;
            if (max < end) {
                chunk = max - off;
                end = max;
            }
            addr += chunk;
            if (m_through_io)
                copy_to_io(off + m_out_buf, k, chunk);
            else
                memcpy_stub((void *)(off + m_out_buf), (void *)k, chunk);
            off = end;
            if (max <= end) {
                total = end;
                break;
            }
        }
    }
    m_header->out_length = total;
    m_regs[2] = 1;
    do {
        long t = time_usec();
        while ((u64)(time_usec() - t) <= 9)
            ;
    } while ((m_regs[0] & 0x80000) == 0);
    m_regs[0] = 0x80000;
    *done = off;
    return 0;
}

class cp_file_handler : public ux_event_handler {
public:
    cp_file_handler(cp_file *f) __attribute__((used));
    virtual ~cp_file_handler() { }
    virtual void handle();

    cp_file *m_file;
};

cp_file_handler::cp_file_handler(cp_file *f)
    : ux_event_handler(0, 0)
{
    m_file = f;
    if (m_outlet != 0)
        m_status = 0;
}

void cp_file_handler::handle()
{
    m_file->wake(0);
}

int cp_channel_attach(u64 channel, u64 flags, u64 outlet, volatile u32 **regs,
                      volatile cp_header **header);
u8 kernel_rsx_client_info(u64 *out, u64 *in);

cp_file::cp_file(const char *name, u64 channel)
    : fs_file(name, 4096, 0, 0)
{
    m_channel = channel;
    m_handler = 0;
    m_out_mem = 0;
    m_in_mem = 0;
    m_out_buf = 0;
    m_in_buf = 0;
    m_out_io = 0;
    m_in_io = 0;
    m_regs = 0;
    m_header = 0;
    m_through_io = 0;
    m_waiter = 0;
    m_error = kernel_rsx_slot_assign(1, m_channel);
    if (m_error != 0)
        return;
    cp_file_handler *h = new (std::nothrow) cp_file_handler(this);
    m_handler = h;
    m_error = irq_thread_status(h);
    if (m_error != 0) {
        m_handler = 0;
        return;
    }
    m_error = cp_channel_attach(m_channel, 0, m_handler->m_outlet, &m_regs, &m_header);
    if (m_error != 0)
        return;
    u64 in = 0, out = 0;
    m_through_io = kernel_rsx_client_info(&out, &in);
    if (m_through_io != 0) {
        m_out_buf = ioif1_address(loader_params()) + out;
        m_in_buf = ioif1_address(loader_params()) + in;
        m_out_io = out & 0xFFFFFF;
        m_in_io = in & 0xFFFFFF;
        m_header->out_addr = m_in_io;
        m_header->in_addr = m_out_io;
    } else {
        setup();
    }
}
