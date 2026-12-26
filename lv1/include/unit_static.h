#ifndef LV1_UNIT_STATIC_H
#define LV1_UNIT_STATIC_H

class unit_static {
public:
    unsigned long m_value;
    unit_static() : m_value(~0UL) {}
};

static unit_static s_unit_static;

#endif
