#ifndef LV1_OUTLET_LISTENER_H
#define LV1_OUTLET_LISTENER_H

#include "io_irq.h"

class outlet_listener : public auto_release_object {
public:
    spin_lock m_lock;
    outlet_ref m_outlet;
    lf_node *m_node;

    outlet_listener();
    virtual ~outlet_listener();
    virtual void rearm();
    void fire();
    void on_eoi(void *source, bool *unmask);
    void attach_outlet(io_irq_outlet *o);
};

#endif
