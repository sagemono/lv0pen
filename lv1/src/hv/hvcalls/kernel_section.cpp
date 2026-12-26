#define LINEAR_TABLE_FIND
#include "lpar.h"
#include "ppe_context.h"
#include "section.h"

kernel_section::~kernel_section()
{
    section_msr(0);
    ppe_context *c = current_context();
    section_list *l = t_sections;
    section_record *r = &t_section;
    section_record *prev = (section_record *)l;
    section_record *p;
    while (__builtin_expect((p = prev->next) != r, 0))
        prev = p;
    section_record *next = r->next;
    prev->next = next;
    if (__builtin_expect(next == 0, 1))
        l->oldest = prev->time;
    sub_10A4();
    c->check_pending_if_idle();
    if (m_nested)
        c->check_pending();
    section_msr((unsigned short)m_msr);
}

kernel_section::kernel_section()
{
    m_nested = false;
    u64 msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    m_msr = msr;
    __asm__ volatile("mfmsr %0" : "=r"(msr));
    __asm__ volatile("mtmsrd %0" : : "r"(msr & ~0x8002UL) : "memory");
    __asm__ volatile("mfspr 13,304" : : : "memory");
    ppe_context *c = current_context();
    if ((m_msr & 0x8000) == 0 && !c->flag_1833()) {
        m_nested = true;
        c->set_flag_1833();
    }
    c->clear_flag_1832();
    section_list *l = t_sections;
    section_record *r = &t_section;
    u64 tb = section_time_base();
    section_record *first = l->first;
    l->first = r;
    r->time = tb;
    r->next = first;
    if (__builtin_expect(first == 0, 1))
        l->oldest = tb;
    section_msr(0xffff);
}

u64 kernel_lpar_set_flag99(u64 id)
{
    kernel_section s;
    lpar *l = 0;
    if (id <= g_partition_table->last_id() && !g_partition_table->is_available(id))
        l = (lpar *)g_partition_table->find(id);
    if (__builtin_expect(l == 0, 0))
        return LV1_STATUS(1, -6);
    l->m_restricted = true;
    return 0;
}
