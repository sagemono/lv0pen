#include "ux_storage_region.h"

#define INTERRUPT_SERVICE_STORAGE_FILE "../src/UX/Kernel/interrupt_service_storage.cc"

static u64 g_storage_event_floods;

void storage_event::notify(u64 value)
{
    m_status = value;
    if (m_file != 0) {
        m_file->wake(0);
        return;
    }
    if (m_thread->m_flags & 1)
        m_thread->wake(0);
}

interrupt_service_storage::interrupt_service_storage()
    : ux_event_handler(0, 0)
{
    g_interrupt_service_storage = this;
    if (m_outlet != 0)
        m_status = 0;
}

long interrupt_service_storage::add(storage_event *e)
{
    ux_list_node *head = &m_events;
    storage_event_entry *n = new (std::nothrow) storage_event_entry;
    int rc = 13;
    if (n != 0) {
        n->m_prev = n;
        ux_list_node *tail = head->m_prev;
        rc = 0;
        n->m_next = head;
        n->m_prev = tail;
        n->m_event = e;
        tail->m_next = n;
        head->m_prev = n;
    }
    return rc;
}

void interrupt_service_storage::handle()
{
    ux_list_node *head = &m_events;
    ux_list_node *n = head->m_next;
    u64 value = 0;
    if (n == head) {
        if (++g_storage_event_floods > 1000) {
            UX_ERROR(INTERRUPT_SERVICE_STORAGE_FILE, 130,
                     "detected a flooding of storage events...\n");
            n = head->m_next;
        }
    }
    while (n != head) {
        storage_event *e = static_cast<storage_event_entry *>(n)->m_event;
        g_storage_event_floods = 0;
        int rc = pmi_storage_check_request(e->m_dev_id, e->m_tag, &value);
        ux_list_node *next = n->m_next;
        if (rc == 0) {
            if (e->m_cancelled) {
                e->unlink();
                delete e;
            } else {
                e->notify(value);
            }
            n->unlink();
            delete n;
        }
        n = next;
    }
}

void interrupt_service_storage::remove(storage_event *e)
{
    for (storage_event_entry *n = static_cast<storage_event_entry *>(m_events.m_next); n != &m_events;
         n = static_cast<storage_event_entry *>(n->m_next)) {
        if (n->m_event == e) {
            n->unlink();
            delete n;
            return;
        }
    }
}

class storage_status_file : public fs_file {
public:
    storage_status_file(const char *name, u64 status) __attribute__((used));
    virtual ~storage_status_file() { }
    virtual int read(u64 addr, u64 size, u64 offset, u64 *done);
    virtual int write(u64 addr, u64 size, u64 offset, u64 *done);
    virtual void pread(void *buf, u64 offset, u64 size);

    u64 m_status;
};

storage_status_file::storage_status_file(const char *name, u64 status)
    : fs_file(name, 8, 0, 0)
{
    m_status = status;
}

void storage_status_file::pread(void *, u64, u64)
{
}

int storage_status_file::write(u64, u64, u64, u64 *)
{
    return -20;
}

int storage_status_file::read(u64 addr, u64 size, u64, u64 *done)
{
    Process *p = current_pthread()->m_process;
    if (size == 8) {
        *done = size;
        return p->copy_user(addr, (char *)&m_status, 8, 1, 1, 0);
    }
    *done = 0;
    return 0;
}
