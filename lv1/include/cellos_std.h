#ifndef LV1_CELLOS_STD_H
#define LV1_CELLOS_STD_H

extern "C" void *memset(void *d, int c, unsigned long n);
extern "C" void *memcpy(void *d, const void *s, unsigned long n);

void *memset_stub(void *d, int c, unsigned long n);
void *memcpy_stub(void *d, const void *s, unsigned long n);
unsigned long strlen_stub(const char *s);
void abort_stub();

namespace std {
void *malloc(unsigned long n);
void free(void *p);

struct nothrow_t { };
extern const nothrow_t nothrow;

template <class T> inline const T &min(const T &a, const T &b) { return b < a ? b : a; }
template <class T> inline const T &max(const T &a, const T &b) { return a < b ? b : a; }
}

void *operator new(unsigned long size, const std::nothrow_t &) throw();
inline void *operator new(unsigned long, void *p) throw() { return p; }

#endif
