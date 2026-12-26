#define FS_FILE_CONTROL_ARGS
#include "ux_storage_region.h"

#define LV1_NET_FILE_CC "../src/UX/file_system/lv1_network/lv1_net_file.cc"

int pmi_net_get_state(u64 *state);
int pmi_net_set_eurus_firmware_buffer(u64 phys, u64 size);
int pmi_net_set_hardware_info(u64 a, u64 b, u64 c);
int pmi_net_connect_irq(u64 outlet);

class lv1_net_file : public storage_file {
public:
    lv1_net_file(const char *name) __attribute__((used));
    virtual ~lv1_net_file();
    virtual bool can_control(u64 cmd);
    virtual bool readable();
    virtual void wake(int kind);
    virtual int wait(select_waiter *w, int kind);
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);

    fs_node *m_handler;
    select_waiter *m_waiter;
};

bool lv1_net_file::can_control(u64 cmd)
{
    return (int)cmd <= 2;
}

bool lv1_net_file::readable()
{
    u64 state = 0;
    pmi_net_get_state(&state);
    switch (state) {
    case 1:
    case 3:
    case 5:
        return true;
    default:
        return false;
    }
}

void lv1_net_file::wake(int kind)
{
    if (m_waiter != 0) {
        m_waiter->notify(this, kind);
        m_waiter = 0;
    }
}

int lv1_net_file::wait(select_waiter *w, int)
{
    m_waiter = w;
    return w->sleep();
}

int lv1_net_set_hardware_info(storage_file *, u64, u64 a, u64 b, u64 c)
{
    int rc = pmi_net_set_hardware_info(a, b, c);
    long result = 0;
    if (rc != 0) {
        UX_ERROR(LV1_NET_FILE_CC, 117, "unexpected: pmi_net_set_hardware_info result = %d\n", rc);
        result = -65535;
    }
    return result;
}

lv1_net_file::~lv1_net_file()
{
    if (m_handler != 0) {
        delete m_handler;
        m_handler = 0;
    }
}

int lv1_net_set_firmware_buffer(storage_file *, u64, u64 addr, u64 size)
{
    Process *p = current_pthread()->m_process;
    u64 phys = 0;
    bool whole = size == p->contiguous(addr, size, &phys);
    int rc = -11;
    if (phys != 0 && whole) {
        int r = pmi_net_set_eurus_firmware_buffer(phys, size);
        switch (r) {
        case 0:
            rc = 0;
            break;
        case -16:
            rc = -11;
            break;
        default:
            UX_ERROR(LV1_NET_FILE_CC, 165,
                     "unexpected: pmi_net_set_eurus_firmware_buffer result = %d\n", r);
            return -65535;
        }
    }
    return rc;
}

int lv1_net_get_state(storage_file *, u64, u64 uaddr)
{
    Process *p = current_pthread()->m_process;
    u64 state = 0;
    if (p->copy_user(uaddr, (char *)&state, 8, 8, 0, 0) != 0)
        return -11;
    pmi_net_get_state(&state);
    return p->copy_user(uaddr, (char *)&state, 8, 8, 1, 0) != 0 ? -256 : 0;
}

int lv1_net_file::read(u64, u64, u64, u64 *done)
{
    if (!readable()) {
        select_waiter *w = new (std::nothrow) select_waiter(
            reinterpret_cast<class PThread *>(current_pthread()));
        if (select_waiter_status(w) != 0)
            return -18;
        int r = wait(w, 0);
        if (w)
            delete w;
        if (r != 0) {
            if (r != 2)
                UX_ERROR(LV1_NET_FILE_CC, 88, "something happens during wait()\n");
            return -13;
        }
    }
    *done = 0;
    return 0;
}

class lv1_net_handler : public ux_event_handler {
public:
    lv1_net_handler(lv1_net_file *f) __attribute__((used));
    virtual ~lv1_net_handler() { }
    virtual void handle();

    lv1_net_file *m_file;
};

lv1_net_handler::lv1_net_handler(lv1_net_file *f)
    : ux_event_handler(0, 0)
{
    m_file = f;
    if (m_outlet != 0)
        m_status = 0;
}

void lv1_net_handler::handle()
{
    m_file->wake(0);
}

lv1_net_file::lv1_net_file(const char *name)
    : storage_file(name, 0), m_handler(0), m_waiter(0)
{
    m_control[0] = (storage_control_fn)pmi_net_set_hardware_info;
    m_control[1] = (storage_control_fn)pmi_net_set_eurus_firmware_buffer;
    m_control[2] = (storage_control_fn)pmi_net_get_state;
    lv1_net_handler *h = new (std::nothrow) lv1_net_handler(this);
    if (h == 0) {
        m_handler = (fs_node *)h;
        m_error = 13;
        return;
    }
    m_handler = (fs_node *)h;
    m_error = pmi_net_connect_irq(h->m_outlet);
}
