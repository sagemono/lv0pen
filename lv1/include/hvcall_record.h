#ifndef LV1_HVCALL_RECORD_H
#define LV1_HVCALL_RECORD_H

typedef unsigned long u64;

typedef void (*hvcall_record_handler)();

struct hvcall_record {
    u64 number;
    hvcall_record_handler handler;
};

template <class F> inline hvcall_record_handler hvcall_handler_of(F f)
{
    return (hvcall_record_handler)f;
}

#define HVCALL_RECORD(name, number, fn) \
    hvcall_record name __attribute__((section(".lv1.hvcall_records"))) = \
        { number, hvcall_handler_of(fn) }

#endif
