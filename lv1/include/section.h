#ifndef LV1_SECTION_H
#define LV1_SECTION_H

typedef unsigned long u64;
typedef unsigned int u32;

extern "C" void sub_27A0(long kind) __attribute__((visibility("hidden")));
extern "C" void sub_10A4() __attribute__((visibility("hidden")));

struct section_record {
    section_record *next;
    u64 time;
};
struct section_list {
    section_record *first;
    u64 time;
    u64 oldest;
};

extern __thread section_list *t_sections;
extern __thread section_record t_section;

static inline u64 section_time_base()
{
    u64 tb;
    do
        __asm__ volatile("mftb %0" : "=r"(tb));
    while (__builtin_expect((u32)tb == 0, 0));
    return tb;
}

static inline void section_msr(u64 v)
{
    __asm__ volatile("mtmsrd %0,1\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(v) : "memory");
}

class hvcall_gate {
public:
    hvcall_gate()
    {
        sub_27A0(1);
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
    ~hvcall_gate()
    {
        section_msr(0);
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
    }
};

class kernel_section {
public:
    bool m_nested;
    u64 m_msr;

    kernel_section();
    ~kernel_section();
};

#endif
