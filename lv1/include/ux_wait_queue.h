#ifndef LV1_UX_WAIT_QUEUE_H
#define LV1_UX_WAIT_QUEUE_H

#include "ux_fs.h"
#include "ux_region_manager.h"

#ifdef WAIT_QUEUE_IMPL
typedef ux_list_node wait_queue;
#else
class wait_queue : public ux_list_node {
public:
    wait_queue();
    virtual ~wait_queue();
};
#endif

class wait_queue_lock : public wait_queue {
public:
    wait_queue_lock(wait_queue *q);
    virtual ~wait_queue_lock();

    wait_queue *m_queue;
    PThread *m_thread;
};

#endif
