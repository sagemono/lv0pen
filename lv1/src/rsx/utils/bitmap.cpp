#include "rsx_driver.h"

#define RSX_FILE "utils/bitmap.cc"

u32 rsx_bitmap::count()
{
    return m_count;
}

void rsx_bitmap::set(u32 index, bool used)
{
    u32 per = m_bits_per_word;
    RSX_ASSERT(index / per < m_words, 138);
    u32 w = index / per;
    u32 b = index % per;
    int bit = used & 1;
    m_bits[w] = (m_bits[w] & ~(1UL << b)) | ((u64)bit << b);
}

rsx_bitmap::~rsx_bitmap()
{
    std::free(m_bits);
    m_bits = 0;
}

rsx_bitmap::rsx_bitmap(u64 base, u64 count, u64 unit)
{
    u32 words = (count >> 6) + 1;
    m_base = base;
    m_unit = unit;
    m_20 = 0;
    m_bits_per_word = 64;
    m_count = count;
    m_words = words;
    m_bits = (u64 *)std::malloc(words * sizeof(u64));
    RSX_ASSERT(m_bits != 0, 36);
    memset(m_bits, 0xFF, 8UL * m_words);
    for (u32 i = 0; i < count; i++)
        set(i, false);
}

long rsx_bitmap::release(u64 address, u32 count)
{
    u64 unit = m_unit;
    if (count == 0)
        return 0;
    u32 i0 = (address - m_base) / unit;
    u32 index = i0;
    for (u32 n = 1;; n++) {
        u32 w = index / m_bits_per_word;
        if (w >= m_words)
            break;
        if (((m_bits[w] >> (index - w * m_bits_per_word)) & 1) == 0)
            break;
        set(index++, false);
        if (count == n)
            return 0;
    }
    return -11;
}

bool rsx_bitmap::allocate(u32 count, u64 *address)
{
    u64 total = m_count;
    if (total == 0)
        return false;
    u32 first = 0;
    if (count != 0) {
        u32 per = m_bits_per_word;
        for (;;) {
            u32 n = 0;
            for (u32 k = 0; k < count; k++) {
                u32 i = first + k;
                u32 w = i / per;
                if (__builtin_expect(w >= m_words, 0))
                    break;
                if ((m_bits[w] >> (i - w * per)) & 1)
                    break;
                n++;
            }
            if (count == n)
                break;
            if (++first >= total)
                return false;
        }
        if (first == (u32)-1)
            return false;
        for (u32 k = 0; k < count; k++)
            set(first + k, true);
    }
    *address = m_base + (u64)first * m_unit;
    return true;
}
