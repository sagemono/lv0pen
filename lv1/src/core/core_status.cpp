#include "ux_runtime.h"

core_status::core_status(int code, long info)
{
    m_code = code;
    m_info = info;
}

void core_status::set_code(int code)
{
    m_code = code;
}

u32 core_status::code()
{
    return m_code;
}

core_status::~core_status()
{
}
