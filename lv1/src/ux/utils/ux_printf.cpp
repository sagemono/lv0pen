#include "ux_runtime.h"

typedef __builtin_va_list va_list;
#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)

typedef unsigned char u_char;
typedef unsigned long u_long;
typedef unsigned long u_quad_t;
typedef long quad_t;

void call_idle_hook(int c);

#define MAXNBUF 65

static const char hex2ascii_data[] = "0123456789abcdefghijklmnopqrstuvwxyz";
#define hex2ascii(hex) (hex2ascii_data[hex])

struct snprintf_arg {
    char *str;
    unsigned long remain;
};

static inline char *ksprintn(char *nbuf, u_long ul, int base, int *lenp)
{
    char *p;

    p = nbuf;
    *p = '\0';
    do {
        *++p = hex2ascii(ul % base);
    } while (ul /= base);
    if (lenp)
        *lenp = p - nbuf;
    return (p);
}

static inline char *ksprintqn(char *nbuf, u_quad_t uq, int base, int *lenp)
{
    char *p;

    p = nbuf;
    *p = '\0';
    do {
        *++p = hex2ascii(uq % base);
    } while (uq /= base);
    if (lenp)
        *lenp = p - nbuf;
    return (p);
}

int ux_kvprintf(char const *fmt, void (*func)(int, void *), void *arg,
                int radix, va_list ap)
{
#define PCHAR(c) {int cc=(c); if (func) (*func)(cc,arg); else *d++ = cc; retval++; }
    char nbuf[MAXNBUF];
    char *p, *q, *d;
    u_char *up;
    int ch, n;
    u_long ul;
    u_quad_t uq;
    int base, lflag, qflag, tmp, width, ladjust, sharpflag, neg, sign, dot;
    int dwidth;
    char padc;
    int retval = 0;

    ul = 0;
    uq = 0;
    if (!func)
        d = (char *)arg;
    else
        d = 0;

    if (fmt == 0)
        fmt = "(fmt null)\n";

    if (radix < 2 || radix > 36)
        radix = 10;

    for (;;) {
        padc = ' ';
        width = 0;
        while ((ch = (u_char)*fmt++) != '%') {
            if (ch == '\0')
                return retval;
            PCHAR(ch);
        }
        qflag = 0; lflag = 0; ladjust = 0; sharpflag = 0; neg = 0;
        sign = 0; dot = 0; dwidth = 0;
reswitch:
        switch (ch = (u_char)*fmt++) {
        case '.':
            dot = 1;
            goto reswitch;
        case '#':
            sharpflag = 1;
            goto reswitch;
        case '+':
            sign = 1;
            goto reswitch;
        case '-':
            ladjust = 1;
            goto reswitch;
        case '%':
            PCHAR(ch);
            break;
        case '*':
            if (!dot) {
                width = va_arg(ap, int);
                if (width < 0) {
                    ladjust = !ladjust;
                    width = -width;
                }
            } else {
                dwidth = va_arg(ap, int);
            }
            goto reswitch;
        case '0':
            if (!dot) {
                padc = '0';
                goto reswitch;
            }
        case '1': case '2': case '3': case '4':
        case '5': case '6': case '7': case '8': case '9':
            for (n = 0;; ++fmt) {
                n = n * 10 + ch - '0';
                ch = *fmt;
                if (ch < '0' || ch > '9')
                    break;
            }
            if (dot)
                dwidth = n;
            else
                width = n;
            goto reswitch;
        case 'b':
            ul = va_arg(ap, int);
            p = va_arg(ap, char *);
            for (q = ksprintn(nbuf, ul, *p++, 0); *q;)
                PCHAR(*q--);

            if (!ul)
                break;

            for (tmp = 0; *p;) {
                n = *p++;
                if (ul & (1 << (n - 1))) {
                    PCHAR(tmp ? ',' : '<');
                    for (; (n = *p) > ' '; ++p)
                        PCHAR(n);
                    tmp = 1;
                } else
                    for (; *p > ' '; ++p)
                        continue;
            }
            if (tmp)
                PCHAR('>');
            break;
        case 'c':
            PCHAR(va_arg(ap, int));
            break;
        case 'D':
            up = va_arg(ap, u_char *);
            p = va_arg(ap, char *);
            if (!width)
                width = 16;
            while (width--) {
                PCHAR(hex2ascii(*up >> 4));
                PCHAR(hex2ascii(*up & 0x0f));
                up++;
                if (width)
                    for (q = p; *q; q++)
                        PCHAR(*q);
            }
            break;
        case 'd':
            if (qflag)
                uq = va_arg(ap, quad_t);
            else if (lflag)
                ul = va_arg(ap, long);
            else
                ul = va_arg(ap, int);
            sign = 1;
            base = 10;
            goto number;
        case 'l':
            if (lflag) {
                lflag = 0;
                qflag = 1;
            } else
                lflag = 1;
            goto reswitch;
        case 'o':
            if (qflag)
                uq = va_arg(ap, u_quad_t);
            else if (lflag)
                ul = va_arg(ap, u_long);
            else
                ul = va_arg(ap, unsigned int);
            base = 8;
            goto nosign;
        case 'p':
            ul = (u_long)va_arg(ap, void *);
            base = 16;
            sharpflag = (width == 0);
            goto nosign;
        case 'q':
            qflag = 1;
            goto reswitch;
        case 'n':
        case 'r':
            if (qflag)
                uq = va_arg(ap, u_quad_t);
            else if (lflag)
                ul = va_arg(ap, u_long);
            else
                ul = sign ?
                    (u_long)va_arg(ap, int) : va_arg(ap, unsigned int);
            base = radix;
            goto number;
        case 's':
            p = va_arg(ap, char *);
            if (p == 0)
                p = "(null)";
            if (!dot)
                n = ux_string_length(p);
            else
                for (n = 0; n < dwidth && p[n]; n++)
                    continue;

            width -= n;

            if (!ladjust && width > 0)
                while (width--)
                    PCHAR(padc);
            while (n--)
                PCHAR(*p++);
            if (ladjust && width > 0)
                while (width--)
                    PCHAR(padc);
            break;
        case 'u':
            if (qflag)
                uq = va_arg(ap, u_quad_t);
            else if (lflag)
                ul = va_arg(ap, u_long);
            else
                ul = va_arg(ap, unsigned int);
            base = 10;
            goto nosign;
        case 'x':
            if (qflag)
                uq = va_arg(ap, u_quad_t);
            else if (lflag)
                ul = va_arg(ap, u_long);
            else
                ul = va_arg(ap, unsigned int);
            base = 16;
            goto nosign;
        case 'z':
            if (qflag)
                uq = va_arg(ap, u_quad_t);
            else if (lflag)
                ul = va_arg(ap, u_long);
            else
                ul = sign ?
                    (u_long)va_arg(ap, int) : va_arg(ap, unsigned int);
            base = 16;
            goto number;
nosign:
            sign = 0;
number:
            if (qflag) {
                if (sign && (quad_t)uq < 0) {
                    neg = 1;
                    uq = -(quad_t)uq;
                }
                p = ksprintqn(nbuf, uq, base, &tmp);
            } else {
                if (sign && (long)ul < 0) {
                    neg = 1;
                    ul = -(long)ul;
                }
                p = ksprintn(nbuf, ul, base, &tmp);
            }
            if (sharpflag && (qflag ? uq != 0 : ul != 0)) {
                if (base == 8)
                    tmp++;
                else if (base == 16)
                    tmp += 2;
            }
            if (neg)
                tmp++;

            if (!ladjust && width && (width -= tmp) > 0)
                while (width--)
                    PCHAR(padc);
            if (neg)
                PCHAR('-');
            if (sharpflag && (qflag ? uq != 0 : ul != 0)) {
                if (base == 8) {
                    PCHAR('0');
                } else if (base == 16) {
                    PCHAR('0');
                    PCHAR('x');
                }
            }

            while (*p)
                PCHAR(*p--);

            if (ladjust && width && (width -= tmp) > 0)
                while (width--)
                    PCHAR(padc);

            break;
        default:
            PCHAR('%');
            if (lflag)
                PCHAR('l');
            PCHAR(ch);
            break;
        }
    }
#undef PCHAR
}

void ux_snprintf_func(int ch, void *arg)
{
    struct snprintf_arg *const info = (struct snprintf_arg *)arg;

    if (info->remain >= 2) {
        *info->str++ = ch;
        info->remain--;
    }
}

void ux_putchar(int c, void *arg)
{
    if (c == '\n') {
        call_idle_hook('\r');
        call_idle_hook('\n');
    } else if (c == '\b' || c == 0x7f) {
        call_idle_hook(c);
        call_idle_hook(' ');
        call_idle_hook(c);
    } else
        call_idle_hook(c);
}

int ux_printf(const char *fmt, ...)
{
    va_list ap;
    int retval;

    va_start(ap, fmt);
    retval = ux_kvprintf(fmt, ux_putchar, 0, 10, ap);
    va_end(ap);
    return retval;
}
