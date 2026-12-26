#include "message_queue.h"

void MessageQueue::receiver_gone()
{
    m_receivers--;
}

void MessageQueue::sender_gone()
{
    m_senders--;
}

void MessageQueue::remove_sender(Waiter *w)
{
    m_send_queue.WaitQueue::remove(w);
}

void MessageQueue::remove_receiver(Waiter *w)
{
    m_recv_queue.WaitQueue::remove(w);
}

void MessageWaiter::cancel(u32 status)
{
    m_thread->unblock(this);
    if (m_kind == MessageQueue::RECEIVE) {
        m_queue->receiver_gone();
        m_queue->remove_receiver(this);
    } else {
        m_queue->sender_gone();
        m_queue->remove_sender(this);
    }
}

Waitable *MessageWaiter::queue()
{
    if (m_kind == MessageQueue::SEND)
        return &m_queue->m_send_queue;
    return &m_queue->m_recv_queue;
}

MessageQueue::MessageQueue(u64 *buffer, u64 size, u32 send_kind, u32 receive_kind)
    : m_count(0), m_senders(0), m_receivers(0), m_capacity(size / sizeof(u64)),
      m_buffer(buffer), m_begin(buffer), m_end(buffer + size / sizeof(u64)),
      m_tail(buffer), m_head(buffer),
      m_send_queue(send_kind), m_recv_queue(receive_kind),
      m_reason(0x2900000)
{
}

void MessageWaitQueue::wakeup(Waiter *w, u32 status)
{
    u8 locked = g_scheduler.lock();
    w->wake(status);
    if (!locked)
        g_scheduler.unlock();
}

u32 MessageQueue::send(Thread *t, u64 message, MessageWaiter *w, u64 timeout,
                       int mode, int absolute)
{
    u8 locked = g_scheduler.lock();
    if (m_receivers != 0) {
        MessageWaiter *r = (MessageWaiter *)m_recv_queue.first();
        r->m_message = message;
        r->wake(0);
    } else if (m_count != m_capacity) {
        *m_tail++ = message;
        if (m_tail == m_end)
            m_tail = m_begin;
        m_count++;
    } else if (mode == OVERWRITE) {
        if (++m_head == m_end)
            m_head = m_begin;
        *m_tail++ = message;
        if (m_tail == m_end)
            m_tail = m_begin;
    } else if (locked) {
        CORE_MISUSE((mode == TIMED ? 0x2800 : 0x2700) | m_reason | 0x1A,
                    "This member function is called when the scheduler is locked.");
        return 17;
    } else {
        char local[sizeof(MessageWaiter) + 16];
        m_senders++;
        if (w == 0)
            w = new (local) MessageWaiter(t, this, SEND);
        w->m_message = message;
        m_send_queue.WaitQueue::enqueue(w);
        if (mode == TIMED) {
            if (!absolute)
                timeout += get_timebase();
            TimeoutCallback tc(&m_send_queue, w, timeout);
            t->block(&m_send_queue, w, 0);
            tc.TimerEvent::arm();
            g_scheduler.unlock();
            tc.TimerEvent::disarm();
        } else {
            t->block(&m_send_queue, w, 0);
            g_scheduler.unlock();
        }
        return w->m_status;
    }
    if (!locked)
        g_scheduler.unlock();
    return 0;
}

u32 MessageQueue::send(u64 message)
{
    return send(current_thread(), message, 0, 0, 0, 0);
}

u32 MessageQueue::receive(Thread *t, u64 *message, MessageWaiter *w, u64 timeout,
                          int mode, int absolute)
{
    u8 locked = g_scheduler.lock();
    if (m_count != 0) {
        u64 m = *m_head++;
        if (m_head == m_end)
            m_head = m_begin;
        *message = m;
        if (m_senders != 0) {
            MessageWaiter *s = (MessageWaiter *)m_send_queue.first();
            s->wake(0);
            *m_tail++ = s->m_message;
            if (m_tail == m_end)
                m_tail = m_begin;
        } else
            m_count--;
    } else if (locked) {
        CORE_MISUSE((mode == TIMED ? 0x2600 : 0x2500) | m_reason | 0x1A,
                    "This member function is called when the scheduler is locked.");
        return 17;
    } else {
        char local[sizeof(MessageWaiter) + 16];
        m_receivers++;
        if (w == 0)
            w = new (local) MessageWaiter(t, this, RECEIVE);
        m_recv_queue.WaitQueue::enqueue(w);
        if (mode == TIMED) {
            if (!absolute)
                timeout += get_timebase();
            TimeoutCallback tc(&m_recv_queue, w, timeout);
            t->block(&m_recv_queue, w, 0);
            tc.TimerEvent::arm();
            g_scheduler.unlock();
            tc.TimerEvent::disarm();
        } else {
            t->block(&m_recv_queue, w, 0);
            g_scheduler.unlock();
        }
        u32 rc = w->m_status;
        if (rc == 0)
            *message = w->m_message;
        return rc;
    }
    if (!locked)
        g_scheduler.unlock();
    return 0;
}

u32 MessageQueue::receive(u64 *message)
{
    return receive(current_thread(), message, 0, 0, 0, 0);
}

MessageQueue::~MessageQueue()
{
    CORE_FATAL_WHILE(!m_send_queue.m_waiters.empty()
                     || !m_recv_queue.m_waiters.empty(),
                     m_reason | 0x71F,
                     "There are some threads waiting on destructing a MessageQueue",
                     this);
}
