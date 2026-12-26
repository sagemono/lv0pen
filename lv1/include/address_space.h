#ifndef LV1_ADDRESS_SPACE_H
#define LV1_ADDRESS_SPACE_H

#include "heap.h"
#include "ref.h"
#include "rw_spin_lock.h"
#include "loader_param.h"
#include "section.h"

#ifdef POST_BOOT_INIT
struct iic_fn_descriptor {
    void *entry, *toc, *env;
};
#endif
struct iic_handler {
#ifdef POST_BOOT_INIT
    union {
        u64 desc[3];
        iic_fn_descriptor fn;
    };
#else
    u64 desc[3];
#endif
    u64 arg;
};
typedef void (*iic_handler_fn)(unsigned int source, u64 status, u64 arg);

class iic {
public:
#ifdef POST_BOOT_INIT
    iic(struct cpu_slot *slot);
#endif
    u64 m_pad0;
    u64 m_regs;
    u64 m_thread;
    iic_handler m_handlers[19];

    void call(unsigned int i, u64 status)
    {
        ((iic_handler_fn)(void *)m_handlers[i].desc)(i, status, m_handlers[i].arg);
    }
    void set_priority(u64 prio);
    void dispatch(section_record *rec);
};

iic *cpu_iic(unsigned int cpu);
#ifdef POST_BOOT_INIT
void iic_set_handler(iic *c, u64 source, void (*fn)(), u64 arg);
#endif

class address_space_base {
public:
    virtual ~address_space_base();
    void *m_data;
    rw_spin_lock m_rw_lock;
    address_space_base() : m_data(0) { }
};

class address_space;
typedef void (*as_hook)(address_space *);
typedef void (*as_init_hook)(u64 *status, address_space *);
extern as_init_hook const g_as_ctors[], g_as_ctors_end[];
extern as_hook const g_as_dtors[], g_as_dtors_end[];
extern char g_segment_block_start[], g_segment_block_end[];

class address_space : public auto_release_object, public address_space_base {
public:
    void *m_htab;
    stockpile *m_pool;
    u64 m_lp_sizes;
    u32 m_lpid;
    int m_htab_order;
    int m_lp_count;

    address_space(u64 *status, int order, int lp_count, u64 lp_sizes);
    address_space(auto_release_object **pool) : auto_release_object(pool)
    {
        m_htab = (void *)memory_size(loader_params());
        m_pool = 0;
        m_lp_sizes = 0x1414000000000000UL;
        m_lpid = 0;
        m_htab_order = 18;
        m_lp_count = 2;
    }
    ~address_space();
};

address_space *lv1_address_space();

#endif
