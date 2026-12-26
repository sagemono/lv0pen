#ifndef LV1_MESSAGE_QUEUE_H
#define LV1_MESSAGE_QUEUE_H

#include "cellos_core.h"

class MessageQueue;

class MessageWaitQueue : public WaitQueue {
public:
    MessageWaitQueue(u32 kind) : WaitQueue(kind) { }
    virtual void wakeup(Waiter *w, u32 status);
};

class MessageWaiter : public Waiter {
public:
    MessageWaiter(Thread *t, MessageQueue *q, u32 kind)
        : Waiter(t, 0)
    {
        m_kind = kind;
        m_queue = q;
    }
    virtual ~MessageWaiter() { }
    virtual Waitable *queue();
    virtual void cancel(u32 status);

    u64 m_message;
    MessageQueue *m_queue;
    u32 m_kind;
};

class MessageQueue {
public:
    enum { SEND = 0, RECEIVE = 1 };
    enum { BLOCK = 0, TIMED = 1, OVERWRITE = 2 };

    MessageQueue(u64 *buffer, u64 size, u32 send_kind, u32 receive_kind);
    ~MessageQueue();

    void receiver_gone();
    void sender_gone();
    void remove_sender(Waiter *w);
    void remove_receiver(Waiter *w);

    u32 send(Thread *t, u64 message, MessageWaiter *w, u64 timeout,
             int mode, int absolute);
    u32 send(u64 message);
    u32 receive(Thread *t, u64 *message, MessageWaiter *w, u64 timeout,
                int mode, int absolute);
    u32 receive(u64 *message);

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
    MessageWaitQueue m_send_queue;
    MessageWaitQueue m_recv_queue;
    u32 m_reason;
};

#endif
