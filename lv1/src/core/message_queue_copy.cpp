#include "cellos_core.h"

class MessageQueueCopy;

class MessageWaitQueueCopy : public WaitQueue {
public:
    MessageWaitQueueCopy(u32 kind) : WaitQueue(kind) { }
    virtual void wakeup(Waiter *w, u32 status);
};

class MessageWaiterCopy : public Waiter {
public:
    virtual ~MessageWaiterCopy();
    virtual Waitable *queue();
    virtual void cancel(u32 status);

    u64 m_message;
    MessageQueueCopy *m_queue;
    u32 m_kind;
};

class MessageQueueCopy {
public:
    enum { SEND = 0, RECEIVE = 1 };

    void receiver_gone();
    void sender_gone();
    void remove_sender(Waiter *w);
    void remove_receiver(Waiter *w);

    u64 m_0[2];
    u32 m_count;
    u32 m_senders;
    u32 m_receivers;
    u32 m_capacity;
    u64 *m_buffer;
    u64 *m_begin;
    u64 *m_end;
    u64 *m_tail;
    u64 *m_head;
    MessageWaitQueueCopy m_send_queue;
    MessageWaitQueueCopy m_recv_queue;
    u32 m_reason;
};

void MessageQueueCopy::receiver_gone()
{
    m_receivers--;
}

void MessageQueueCopy::sender_gone()
{
    m_senders--;
}

void MessageQueueCopy::remove_sender(Waiter *w)
{
    m_send_queue.WaitQueue::remove(w);
}

void MessageQueueCopy::remove_receiver(Waiter *w)
{
    m_recv_queue.WaitQueue::remove(w);
}

void MessageWaiterCopy::cancel(u32 status)
{
    m_thread->unblock(this);
    if (m_kind == MessageQueueCopy::RECEIVE) {
        m_queue->receiver_gone();
        m_queue->remove_receiver(this);
    } else {
        m_queue->sender_gone();
        m_queue->remove_sender(this);
    }
}

MessageWaiterCopy::~MessageWaiterCopy()
{
}

Waitable *MessageWaiterCopy::queue()
{
    if (m_kind == MessageQueueCopy::SEND)
        return &m_queue->m_send_queue;
    return &m_queue->m_recv_queue;
}

void MessageWaitQueueCopy::wakeup(Waiter *w, u32 status)
{
    u8 locked = g_scheduler.lock();
    w->wake(status);
    if (!locked)
        g_scheduler.unlock();
}
