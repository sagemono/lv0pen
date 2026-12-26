#include "ux_storage_region.h"
#include "pmpi.h"

#define STORAGE_DETECTOR_FILE_CC "../src/UX/file_system/lv1_storage/storage_detector_file.cc"

class storage_detector_file : public region_file {
public:
    storage_detector_file(const char *name) __attribute__((used));
    virtual ~storage_detector_file() { }
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void wake(int kind);
    virtual int wait(select_waiter *w, int kind);
    virtual int open();
    virtual bool readable();
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);

    select_waiter *m_waiter;
    storage_event *m_pending;
    bool m_detected;
    char m_event[sizeof(storage_event)];
} __attribute__((packed));

storage_detector_file::storage_detector_file(const char *name)
    : region_file(name)
{
    m_dev_id = 0;
    m_status = 0;
    m_waiter = 0;
    m_pending = 0;
    m_detected = 0;
    u64 muid = 0;
    kernel_allocate_partition_memory(1, 4096, 12, 0, 0, &m_dev_id, &muid);
    kernel_lpar_translate(1, m_dev_id, (u64 *)&m_status);
    pmi_storage_open_device(4, -1, 0);
    pmi_storage_connect_irq(4, -1, g_interrupt_service_storage->m_outlet, 0);
}

int storage_detector_file::write(u64, u64, u64, u64 *)
{
    return -20;
}

void storage_detector_file::wake(int kind)
{
    if (kind == 0) {
        storage_event *e = m_pending;
        m_detected = 1;
        e->~storage_event();
        m_pending = 0;
    }
    if (m_waiter != 0) {
        m_waiter->notify(this, kind);
        m_waiter = 0;
    }
}

int storage_detector_file::wait(select_waiter *w, int)
{
    m_waiter = w;
    return w->sleep();
}

int storage_detector_file::open()
{
    if (m_open_count != 0)
        return -31;
    u64 *s = m_status;
    s[0] = 0;
    s[1] = 2;
    u64 port = 0;
    pmi_storage_write(-1, 0, 0, 1, 0, m_dev_id, &port);
    u64 value = 0;
    pmi_storage_check_request(-1, port, &value);
    return fs_file::open();
}

bool storage_detector_file::readable()
{
    bool r = true;
    if (m_detected == 0) {
        r = false;
        if (m_pending == 0) {
            u64 port = 0;
            pmi_storage_read(-1, 0, 0, 1, 0, m_dev_id, &port);
            u64 value = 0;
            int rc = pmi_storage_check_request(-1, port, &value);
            r = true;
            if (rc == -6) {
                PThread *thread = current_pthread();
                storage_event *e = new (m_event) storage_event;
                e->m_thread = thread;
                e->m_dev_id = -1;
                e->m_status = -1;
                e->m_file = this;
                e->m_cancelled = 0;
                m_pending = e;
                e->m_tag = port;
                g_interrupt_service_storage->add(e);
                return false;
            }
            m_detected = 1;
        }
    }
    return r;
}

int storage_detector_file::read(u64 addr, u64 size, u64, u64 *done)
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
                UX_ERROR(STORAGE_DETECTOR_FILE_CC, 137, "something happens during wait()\n");
            return -13;
        }
    }
    Process *p = current_pthread()->m_process;
    u64 len = size;
    u64 n = 0;
    if (len > 4096)
        len = 4096;
    int rc = p->copy_user(addr, (char *)m_status, len, 1, 1, &n);
    *done = n;
    if (m_detected)
        m_detected = 0;
    return rc;
}
