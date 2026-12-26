#ifndef LV1_UX_RESOURCE_H
#define LV1_UX_RESOURCE_H

#include "ux_region_manager.h"

class Process;

extern long g_ux_resources;

class ux_resource : public ux_list_node {
public:
    ux_resource(u64 key, int kind);
    virtual ~ux_resource();

    Process *m_owner;
    int m_status;
    u64 m_key;
    int m_kind;
};

int ux_resource_status(ux_resource *r);

class ux_object_resource : public ux_resource {
public:
    ux_object_resource(u64 key, ux_list_node *object);
    virtual ~ux_object_resource();

    ux_list_node *m_object;
};

#endif
