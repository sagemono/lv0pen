#ifndef LV1_EVENT_PORT_H
#define LV1_EVENT_PORT_H

#include "hvcall.h"
#include "lpar.h"

static inline void *table_get(const linear_table_detail::table *t, u64 id)
{
    int found = id <= t->last_id();
    if (__builtin_expect(found, 1)) {
        if (!__builtin_expect(t->is_available(id), 0))
            return t->at(id);
        found = 0;
    }
    return (void *)(long)found;
}

static inline lpar_object *find_object(u64 id)
{
    return (lpar_object *)table_get(&t_partition->m_objects, id);
}

#endif
