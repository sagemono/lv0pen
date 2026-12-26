#ifndef LV1_ONCE_H
#define LV1_ONCE_H

#include "cellos_std.h"
#include "console.h"

typedef unsigned int u32;

extern "C" void once_abort() __asm__("abort");

template <class T> class once {
public:
    union {
        char m_bytes[sizeof(T)];
        u32 m_align;
    };
    volatile u32 m_state;

    static u32 compare_and_swap(volatile u32 *p, u32 expected, u32 v)
    {
        u32 old;
        __asm__ volatile("1: lwarx %0,0,%1\n\tcmpw %0,%2\n\tbne- 2f\n\tstwcx. %3,0,%1\n\tbne- 1b\n2:"
                         : "=&r"(old) : "r"(p), "r"(expected), "r"(v) : "cr0", "memory");
        return old;
    }

    T *get()
    {
        if (__builtin_expect(m_state != 2, 1)) {
            switch ((int)compare_and_swap(&m_state, 0, 1)) {
            case 0:
                new (m_bytes) T;
                __asm__ volatile("lwsync" ::: "memory");
                m_state = 2;
                break;
            case 1:
                __asm__ volatile("mr 1,1");
                while (m_state != 2)
                    ;
                __asm__ volatile("mr 2,2");
                break;
            case 2:
                break;
            default:
                abort();
            }
        }
        return (T *)m_bytes;
    }
};

#endif
