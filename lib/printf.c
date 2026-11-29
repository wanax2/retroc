/* printf.c - formatted output engine */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <conio.h>

typedef int (*__putfn)(int c, void *arg);

#if defined(__WIN64__)
typedef unsigned long long __umax;
typedef long long __smax;
#else
typedef unsigned long __umax;
typedef long __smax;
#endif

/* Convert |v| to decimal digits.  mode 'f': prec digits after point.
   mode 'e': prec+1 significant digits.  Writes digits to buf, sets *exp10
   (position of decimal point relative to first digit) and returns digit count. */
static int __fdigits(double v, int prec, int mode, char *buf, int *exp10)
{
    int e = 0, n, i, ndig;
    double scale;
    static double big[] = { 1e1, 1e2, 1e4, 1e8, 1e16, 1e32, 1e64, 1e128, 1e256 };
    if (v == 0.0) {
        ndig = (mode == 'f') ? prec + 1 : prec + 1;
        for (i = 0; i < ndig && i < 40; i++) buf[i] = '0';
        *exp10 = 1;
        return ndig;
    }
#if defined(__WIN64__)
    /* no 80-bit FPU: take the integer part exactly to avoid rounding errors from scaling */
    if (v >= 1.0 && v < 18446744073709551616.0) {
        unsigned long long ip = (unsigned long long)v;
        double frac = v - (double)ip;
        char tmp[24];
        int ni = 0;
        while (ip) { tmp[ni++] = (char)('0' + (int)(ip % 10)); ip /= 10; }
        e = ni - 1;
        ndig = (mode == 'f') ? e + 1 + prec : prec + 1;
        if (ndig < 0) ndig = 0;
        if (ndig > 38) ndig = 38;
        n = ndig;
        for (i = 0; i <= n && i < 40; i++) {
            if (i < ni) buf[i] = tmp[ni - 1 - i];
            else if (i < 17 + 4) { int d; frac *= 10.0; d = (int)frac; if (d > 9) d = 9; frac -= d; buf[i] = (char)('0' + d); }
            else buf[i] = '0';
        }
        goto round;
    }
#endif
    /* normalize into [1,10) */
    if (v >= 10.0) {
        for (i = 8; i >= 0; i--) if (v >= big[i]) { v /= big[i]; e += 1 << i; }
    } else if (v < 1.0) {
        for (i = 8; i >= 0; i--) if (v < 1.0 / big[i] * 10.0) { v *= big[i]; e -= 1 << i; }
        while (v < 1.0) { v *= 10.0; e--; }
    }
    while (v >= 10.0) { v /= 10.0; e++; }
    /* number of digits to produce */
    if (mode == 'f') ndig = e + 1 + prec;
    else ndig = prec + 1;
    if (ndig < 0) ndig = 0;
    if (ndig > 38) ndig = 38;
    n = ndig;
    for (i = 0; i <= n && i < 40; i++) {
        int d;
        if (i < 17) {
            d = (int)v;
            if (d > 9) d = 9;
            if (d < 0) d = 0;
            buf[i] = (char)('0' + d);
            v = (v - d) * 10.0;
        } else buf[i] = '0';
    }
#if defined(__WIN64__)
round:
#endif
    /* round using digit n */
    if (n < 40 && buf[n] >= '5') {
        i = n - 1;
        while (i >= 0) {
            if (buf[i] == '9') { buf[i] = '0'; i--; }
            else { buf[i]++; break; }
        }
        if (i < 0) {
            /* carried out: 999 -> 1000 */
            for (i = n; i > 0; i--) buf[i] = buf[i - 1];
            buf[0] = '1';
            e++;
            if (mode == 'f') n++;
        }
    }
    (void)scale;
    *exp10 = e + 1;
    return n;
}

/* format a double; returns length.  out must hold ~350 chars for %f of huge values */
static int __fltfmt(char *out, double v, int prec, int conv, int alt, int *isneg)
{
    char dig[48];
    int nd, e10, i, k = 0, upper = (conv == 'E' || conv == 'G');
    int c = conv | 0x20;
    unsigned char *b = (unsigned char *)&v;
    *isneg = (b[7] & 0x80) != 0;
    if ((b[7] & 0x7F) == 0x7F && (b[6] & 0xF0) == 0xF0) {
        int nan = (b[6] & 0x0F) || b[5] || b[4] || b[3] || b[2] || b[1] || b[0];
        strcpy(out, nan ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf"));
        if (nan) *isneg = 0;
        return 3;
    }
    if (*isneg) v = -v;
    if (prec < 0) prec = 6;
    if (c == 'g') {
        int p = prec ? prec : 1;
        nd = __fdigits(v, p - 1, 'e', dig, &e10);
        if (v == 0.0) e10 = 1;
        if (e10 - 1 < -4 || e10 - 1 >= p) { c = 'e'; prec = p - 1; }
        else { c = 'f'; prec = p - e10; }
        if (!alt) {
            /* strip trailing zeros later */
        }
        if (c == 'f') {
            nd = __fdigits(v, prec, 'f', dig, &e10);
        } else nd = __fdigits(v, prec, 'e', dig, &e10);
        if (c == 'f') {
            if (e10 <= 0) { out[k++] = '0'; if (prec > 0 || alt) out[k++] = '.'; for (i = 0; i < -e10 && i < prec; i++) out[k++] = '0'; for (i = 0; i < nd && k < 340; i++) out[k++] = dig[i]; }
            else { for (i = 0; i < e10; i++) out[k++] = i < nd ? dig[i] : '0'; if (prec > 0 || alt) out[k++] = '.'; for (; i < nd; i++) out[k++] = dig[i]; }
            if (!alt && prec > 0) { while (k > 0 && out[k - 1] == '0') k--; if (k > 0 && out[k - 1] == '.') k--; }
            out[k] = 0;
            return k;
        }
        out[k++] = dig[0];
        if (prec > 0 || alt) out[k++] = '.';
        for (i = 1; i < nd; i++) out[k++] = dig[i];
        if (!alt) { while (k > 0 && out[k - 1] == '0') k--; if (k > 0 && out[k - 1] == '.') k--; }
        e10 = (v == 0.0) ? 0 : e10 - 1;
        goto expo;
    }
    if (c == 'f') {
        nd = __fdigits(v, prec, 'f', dig, &e10);
        if (v == 0.0) e10 = 1;
        if (e10 <= 0) {
            out[k++] = '0';
            if (prec > 0 || alt) out[k++] = '.';
            for (i = 0; i < prec; i++) out[k++] = (i < -e10) ? '0' : ((i + e10) < nd ? dig[i + e10] : '0');
        } else {
            for (i = 0; i < e10; i++) out[k++] = i < nd ? dig[i] : '0';
            if (prec > 0 || alt) out[k++] = '.';
            for (i = 0; i < prec; i++) out[k++] = (e10 + i) < nd ? dig[e10 + i] : '0';
        }
        out[k] = 0;
        return k;
    }
    /* e */
    nd = __fdigits(v, prec, 'e', dig, &e10);
    out[k++] = dig[0];
    if (prec > 0 || alt) out[k++] = '.';
    for (i = 1; i <= prec; i++) out[k++] = i < nd ? dig[i] : '0';
    e10 = (v == 0.0) ? 0 : e10 - 1;
expo:
    out[k++] = upper ? 'E' : 'e';
    if (e10 < 0) { out[k++] = '-'; e10 = -e10; } else out[k++] = '+';
    if (e10 >= 100) { out[k++] = (char)('0' + e10 / 100); e10 %= 100; }
    out[k++] = (char)('0' + e10 / 10);
    out[k++] = (char)('0' + e10 % 10);
    out[k] = 0;
    return k;
}

int __vprinter(__putfn put, void *arg, const char *fmt, va_list ap)
{
    int count = 0;
    char buf[360];
    while (*fmt) {
        int left = 0, plus = 0, space = 0, alt = 0, zero = 0, width = 0, prec = -1, size = 0, isfar = 0;
        char *s;
        int len, neg = 0, i;
        char prefix[3];
        int plen = 0;
        if (*fmt != '%') { put(*fmt++, arg); count++; continue; }
        fmt++;
        for (;;) {
            if (*fmt == '-') left = 1;
            else if (*fmt == '+') plus = 1;
            else if (*fmt == ' ') space = 1;
            else if (*fmt == '#') alt = 1;
            else if (*fmt == '0') zero = 1;
            else break;
            fmt++;
        }
        if (*fmt == '*') { width = va_arg(ap, int); if (width < 0) { left = 1; width = -width; } fmt++; }
        else while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            fmt++;
            prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
            else while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0');
        }
        for (;;) {
            if (*fmt == 'h') size = 'h';
#if defined(__WIN64__)
            else if (*fmt == 'l') size = size == 'l' ? 'q' : 'l';
            else if (*fmt == 'I' && fmt[1] == '6' && fmt[2] == '4') { size = 'q'; fmt += 2; }
            else if (*fmt == 'I' && fmt[1] == '3' && fmt[2] == '2') { size = 'l'; fmt += 2; }
            else if (*fmt == 'z' || *fmt == 't' || *fmt == 'j') size = 'q';
#else
            else if (*fmt == 'l') size = 'l';
#endif
            else if (*fmt == 'L') size = 'L';
            else if (*fmt == 'F') isfar = 1;
            else if (*fmt == 'N') isfar = 0;
            else break;
            fmt++;
        }
        s = buf;
        switch (*fmt) {
        case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': case 'b': {
            __umax v;
            int base = 10, c = *fmt;
            char *p = buf + sizeof(buf) - 1;
#if defined(__WIN64__)
            if (size == 'q' || size == 'L') v = va_arg(ap, unsigned long long);
            else
#endif
            if (size == 'l') v = (c == 'd' || c == 'i') ? (__umax)(__smax)va_arg(ap, long) : (__umax)va_arg(ap, unsigned long);
            else if (c == 'd' || c == 'i') v = (__umax)(__smax)va_arg(ap, int);
            else v = (unsigned)va_arg(ap, unsigned);
            if (size == 'h') v = (c == 'd' || c == 'i') ? (__umax)(__smax)(short)v : (unsigned short)v;
            if (c == 'd' || c == 'i') {
                if ((__smax)v < 0) { neg = 1; v = -(__smax)v; }
            } else if (c == 'o') base = 8;
            else if (c == 'x' || c == 'X') base = 16;
            else if (c == 'b') base = 2;
            *p = 0;
            if (v == 0 && prec != 0) *--p = '0';
            while (v) {
                int d = (int)(v % base);
                *--p = (char)(d < 10 ? '0' + d : (c == 'X' ? 'A' : 'a') + d - 10);
                v /= base;
            }
            len = (int)(buf + sizeof(buf) - 1 - p);
            while (len < prec) { *--p = '0'; len++; }
            if (alt && c == 'o' && *p != '0') { *--p = '0'; len++; }
            if (alt && (c == 'x' || c == 'X') && len && !(len == 1 && *p == '0')) { prefix[plen++] = '0'; prefix[plen++] = (char)c; }
            if (neg) prefix[plen++] = '-';
            else if (plus && (c == 'd' || c == 'i')) prefix[plen++] = '+';
            else if (space && (c == 'd' || c == 'i')) prefix[plen++] = ' ';
            s = p;
            if (prec >= 0) zero = 0;
            break;
        }
        case 'p': {
            unsigned off, seg = 0;
            static char hex[] = "0123456789ABCDEF";
            char *p = buf;
#if defined(__WIN64__)
            unsigned long long pv = (unsigned long long)va_arg(ap, void *);
            (void)off; (void)seg;
            for (i = 60; i >= 0; i -= 4) *p++ = hex[(int)(pv >> i) & 15];
#else
            if (isfar) { void far *fp = va_arg(ap, void far *); off = (unsigned)fp; seg = (unsigned)((unsigned long)fp >> 16); }
            else off = (unsigned)va_arg(ap, void *);
            if (isfar) { for (i = 12; i >= 0; i -= 4) *p++ = hex[(seg >> i) & 15]; *p++ = ':'; }
            for (i = 12; i >= 0; i -= 4) *p++ = hex[(off >> i) & 15];
#endif
            *p = 0;
            len = (int)(p - buf);
            zero = 0;
            break;
        }
        case 'c':
            buf[0] = (char)va_arg(ap, int);
            buf[1] = 0;
            len = 1;
            zero = 0;
            break;
        case 's':
            if (isfar) {
                char far *fs = va_arg(ap, char far *);
                int k = 0;
                if (!fs) fs = (char far *)"(null)";
                while (fs[k] && (prec < 0 || k < prec) && k < 350) { buf[k] = fs[k]; k++; }
                buf[k] = 0;
                len = k;
            } else {
                s = va_arg(ap, char *);
                if (!s) s = "(null)";
                len = 0;
                while (s[len] && (prec < 0 || len < prec)) len++;
            }
            zero = 0;
            break;
        case 'f': case 'e': case 'E': case 'g': case 'G': {
            double v;
            if (size == 'L') v = (double)va_arg(ap, long double);
            else v = va_arg(ap, double);
            len = __fltfmt(buf, v, prec, *fmt, alt, &neg);
            if (neg) prefix[plen++] = '-';
            else if (plus) prefix[plen++] = '+';
            else if (space) prefix[plen++] = ' ';
            if (buf[0] == 'n' || buf[0] == 'i' || buf[0] == 'N' || buf[0] == 'I') zero = 0;
            break;
        }
        case 'n':
            if (size == 'l') *va_arg(ap, long *) = count;
#if defined(__WIN64__)
            else if (size == 'q') *va_arg(ap, long long *) = count;
#endif
            else *va_arg(ap, int *) = count;
            fmt++;
            continue;
        case '%':
            put('%', arg);
            count++;
            fmt++;
            continue;
        case 0:
            return count;
        default:
            put(*fmt, arg);
            count++;
            fmt++;
            continue;
        }
        fmt++;
        if (!left && !zero) for (i = len + plen; i < width; i++) { put(' ', arg); count++; }
        for (i = 0; i < plen; i++) { put(prefix[i], arg); count++; }
        if (!left && zero) for (i = len + plen; i < width; i++) { put('0', arg); count++; }
        for (i = 0; i < len; i++) { put(s[i], arg); count++; }
        if (left) for (i = len + plen; i < width; i++) { put(' ', arg); count++; }
    }
    return count;
}

static int __putfile(int c, void *arg) { return _fputc(c, (FILE *)arg); }
static int __putstr(int c, void *arg) { char **pp = (char **)arg; *(*pp)++ = (char)c; return c; }
static int __putcon(int c, void *arg) { (void)arg; return putch(c); }

int vfprintf(FILE *fp, const char *fmt, va_list ap) { return __vprinter(__putfile, fp, fmt, ap); }
int vprintf(const char *fmt, va_list ap) { return __vprinter(__putfile, stdout, fmt, ap); }

int vsprintf(char *buf, const char *fmt, va_list ap)
{
    char *p = buf;
    int n = __vprinter(__putstr, &p, fmt, ap);
    *p = 0;
    return n;
}

int printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    return __vprinter(__putfile, stdout, fmt, ap);
}

int fprintf(FILE *fp, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    return __vprinter(__putfile, fp, fmt, ap);
}

int sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    char *p = buf;
    int n;
    va_start(ap, fmt);
    n = __vprinter(__putstr, &p, fmt, ap);
    *p = 0;
    return n;
}

int cprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    return __vprinter(__putcon, 0, fmt, ap);
}
