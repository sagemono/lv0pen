#define UX_LIST_NODE_ATTR __attribute__((used))
#define WAIT_QUEUE_IMPL
#include "ux_wait_queue.h"
#include "ux_storage_region.h"

wait_queue_lock::wait_queue_lock(wait_queue *q)
{
    m_queue = q;
    m_thread = current_pthread();
    q = m_queue;
    ux_list_node *first = q->m_next;
    q->link_before(this);
    bool waited = q != first;
    bool sleep = waited;
    if (sleep)
        m_thread->sleep(0, 0);
}

wait_queue_lock::~wait_queue_lock()
{
    ux_list_node *q = m_queue;
    for (ux_list_node *i = q->m_next; i != q; i = q->m_next) {
        PThread *t = static_cast<wait_queue_lock *>(i)->m_thread;
        if (t->m_flags & 1) {
            t->wake(0);
            q = m_queue;
        }
        i->unlink();
    }
}
