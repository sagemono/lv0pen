#include "ux_resource.h"
#include "ux_fs.h"

long g_ux_resources;

int ux_resource_status(ux_resource *r)
{
    if (r == 0)
        return 13;
    int status = r->m_status;
    if (status != 0)
        delete r;
    return status;
}

ux_resource::ux_resource(u64 key, int kind)
    : m_owner(0), m_status(-1), m_key(key), m_kind(kind)
{
    g_ux_resources++;
}

ux_resource::~ux_resource()
{
    g_ux_resources--;
    unlink();
    m_owner = 0;
}

ux_object_resource::~ux_object_resource()
{
    if (m_object != 0)
        delete m_object;
}

ux_object_resource::ux_object_resource(u64 key, ux_list_node *object)
    : ux_resource(key, 3), m_object(object)
{
    Process *p = current_pthread()->m_process;
    m_owner = p;
    p->add_child((ux_link *)this);
    m_status = 0;
}
