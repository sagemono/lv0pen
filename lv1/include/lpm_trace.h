#ifndef LV1_LPM_TRACE_H
#define LV1_LPM_TRACE_H

#include "lpm.h"
#include "memory_segment.h"

struct lpm_trace_flags {
    bool m_count;
    bool m_once;
};

struct lpm_trace_setup {
    u32 m_node;
    u32 m_type;
    u64 m_arg3;
    u64 m_limit;
    u64 m_addr;
    memory_segment *m_mem;
    u64 m_control;
    lpm_trace_flags m_flags;

    lpm_trace_setup() { }
};

lpm_trace_setup *lpm_trace_setup_mode(lpm_trace_setup *s, u64 mode);

class lpm_trace_store {
public:
    lpm_trace_setup m_setup;
    u64 m_bytes;
    u64 m_size;
    u64 m_start;
    char *m_base;
    lpm_regs *m_regs;

    lpm_trace_store(const lpm_trace_setup *s, lpm_regs *regs)
        : m_setup(*s), m_bytes(0), m_size(0), m_start(0), m_base(0), m_regs(regs) { }

    virtual u64 init();
    virtual void start();
    virtual void stop();
#ifdef LPM_TRACE_UNIT
    virtual long copy_out(u64 offset, u64 size, u64 *copied);
#else
    virtual int copy_out(u64 offset, u64 size, u64 *copied);
#endif
    virtual u64 map(lpm_trace_map *req, u64 *out);
    virtual ~lpm_trace_store() { }
};

#define LPM_TRACE_RING_SIZE     16384

class lpm_trace_internal : public lpm_trace_store {
public:
    u64 m_ring[LPM_TRACE_RING_SIZE / 8 + 1];

    lpm_trace_internal(const lpm_trace_setup *s, lpm_regs *regs);
    ~lpm_trace_internal();
    u64 init();
    void start();
    void stop();
};

class spider_ddr {
public:
    char *m_regs;
    u64 m_ticks_per_usec;
    u64 m_size;

    char *base();
    u32 update_600(u32 v, u32 mask);
    u32 update_650(u32 v, u32 mask);
    void set_640(u32 v);
    u32 get_640();
    u32 get_630();
    void set_620(u32 n);
    int set_window(u64 start, u64 size, bool keep);
};
extern spider_ddr *g_spider_ddr;

class lpm_trace_ddr : public lpm_trace_store {
public:
    spider_ddr *m_ddr;
    u64 m_pos;
    bool m_full;
    bool m_wrapped;

    lpm_trace_ddr(const lpm_trace_setup *s, lpm_regs *regs);
    ~lpm_trace_ddr();
    u64 init();
    void start();
    void stop();
    u64 map(lpm_trace_map *req, u64 *out);
};

#define LPM_MAP_BAD_ALIGN       (LPM_MAP_TAG | 4)
#define LPM_MAP_BAD_LENGTH      (LPM_MAP_TAG | 5)
#define LPM_MAP_BAD_SHIFT       (LPM_MAP_TAG | 6)
#define LPM_MAP_BAD_RANGE       (LPM_MAP_TAG | 8)

#endif
