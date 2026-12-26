#ifndef LV1_BE_RAS_H
#define LV1_BE_RAS_H

typedef unsigned long u64;

class fir_unit {
public:
    int m_node;
    u64 m_regs;

#ifdef BE_RAS_UNIT
    fir_unit(unsigned int node);
#else
    fir_unit(int node);
#endif
    virtual void init();
    virtual void detect();
    virtual void dump();
    virtual ~fir_unit() { }
};

#endif
