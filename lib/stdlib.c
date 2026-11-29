/* stdlib.c - conversions, sorting, random numbers, environment */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>

int abs(int x) { return x < 0 ? -x : x; }
long labs(long x) { return x < 0 ? -x : x; }
div_t div(int n, int d) { div_t r; r.quot = n / d; r.rem = n % d; return r; }
ldiv_t ldiv(long n, long d) { ldiv_t r; r.quot = n / d; r.rem = n % d; return r; }

unsigned long strtoul(const char *s, char **endp, int base)
{
    const char *p = s, *start;
    unsigned long v = 0, lim;
    int neg = 0, any = 0, overflow = 0, d;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && isxdigit((unsigned char)p[2])) { p += 2; base = 16; }
    else if (base == 0) base = (*p == '0') ? 8 : 10;
    start = p;
    lim = 0xFFFFFFFFUL / (unsigned)base;
    for (;; p++) {
        int c = (unsigned char)*p;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'Z') d = c - 'A' + 10;
        else break;
        if (d >= base) break;
        any = 1;
        if (v > lim) overflow = 1;
        v = v * base + d;
    }
    (void)start;
    if (endp) *endp = (char *)(any ? p : s);
    if (overflow) { errno = ERANGE; return 0xFFFFFFFFUL; }
    return neg ? -v : v;
}

long strtol(const char *s, char **endp, int base)
{
    const char *p = s;
    unsigned long v;
    int neg = 0;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '-') neg = 1;
    v = strtoul(s, endp, base);
    if (neg) {
        if ((long)v > 0 || (v != 0 && -(long)v > 0 && v > 0x80000000UL)) { }
        return (long)v;
    }
    if (v > 0x7FFFFFFFUL) { errno = ERANGE; return 0x7FFFFFFFL; }
    return (long)v;
}

long atol(const char *s) { return strtol(s, NULL, 10); }
int atoi(const char *s) { return (int)strtol(s, NULL, 10); }

double strtod(const char *s, char **endp)
{
    const char *p = s;
    double v = 0.0, scale;
    int neg = 0, any = 0, e = 0, eneg = 0, ex = 0;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
    while (isdigit((unsigned char)*p)) { v = v * 10.0 + (*p - '0'); p++; any = 1; }
    if (*p == '.') {
        p++;
        while (isdigit((unsigned char)*p)) { v = v * 10.0 + (*p - '0'); e--; p++; any = 1; }
    }
    if (!any) { if (endp) *endp = (char *)s; return 0.0; }
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        if (*q == '-') { eneg = 1; q++; } else if (*q == '+') q++;
        if (isdigit((unsigned char)*q)) {
            while (isdigit((unsigned char)*q)) { if (ex < 2000) ex = ex * 10 + (*q - '0'); q++; }
            p = q;
            e += eneg ? -ex : ex;
        }
    }
    if (endp) *endp = (char *)p;
    if (e) {
        double base = 10.0;
        int n = e < 0 ? -e : e;
        scale = 1.0;
        while (n) { if (n & 1) scale *= base; base *= base; n >>= 1; }
        if (e < 0) v /= scale; else v *= scale;
    }
    return neg ? -v : v;
}

double atof(const char *s) { return strtod(s, NULL); }

char *ultoa(unsigned long v, char *buf, int radix)
{
    char tmp[34];
    int i = 0, j = 0;
    if (radix < 2 || radix > 36) { buf[0] = 0; return buf; }
    do { int d = (int)(v % radix); tmp[i++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= radix; } while (v);
    while (i) buf[j++] = tmp[--i];
    buf[j] = 0;
    return buf;
}

char *ltoa(long v, char *buf, int radix)
{
    if (radix == 10 && v < 0) { buf[0] = '-'; ultoa((unsigned long)-v, buf + 1, radix); return buf; }
    return ultoa((unsigned long)v, buf, radix);
}

char *itoa(int v, char *buf, int radix)
{
    if (radix == 10) return ltoa((long)v, buf, 10);
    return ultoa((unsigned long)(unsigned)v, buf, radix);
}

static unsigned long _randseed = 1;
int rand(void) { _randseed = _randseed * 22695477UL + 1; return (int)((_randseed >> 16) & 0x7FFF); }
void srand(unsigned seed) { _randseed = seed; }

static void _swapbytes(char *a, char *b, size_t n) { char t; while (n--) { t = *a; *a++ = *b; *b++ = t; } }

static void _qsort(char *base, size_t n, size_t w, int (*cmp)(const void *, const void *))
{
    while (n > 1) {
        size_t i, last = 0;
        char *mid = base + (n / 2) * w;
        _swapbytes(base, mid, w);
        for (i = 1; i < n; i++)
            if (cmp(base + i * w, base) < 0) { last++; _swapbytes(base + last * w, base + i * w, w); }
        _swapbytes(base, base + last * w, w);
        /* recurse into smaller half, loop on larger */
        if (last < n - last - 1) { _qsort(base, last, w, cmp); base += (last + 1) * w; n = n - last - 1; }
        else { _qsort(base + (last + 1) * w, n - last - 1, w, cmp); n = last; }
    }
}

void qsort(void *base, size_t n, size_t w, int (*cmp)(const void *, const void *)) { _qsort((char *)base, n, w, cmp); }

void *bsearch(const void *key, const void *base, size_t n, size_t w, int (*cmp)(const void *, const void *))
{
    const char *b = (const char *)base;
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = cmp(key, b + mid * w);
        if (c == 0) return (void *)(b + mid * w);
        if (c < 0) hi = mid; else lo = mid + 1;
    }
    return NULL;
}

void *lfind(const void *key, const void *base, size_t *num, size_t width, int (*fcmp)(const void *, const void *))
{
    const char *b = (const char *)base;
    size_t i;
    for (i = 0; i < *num; i++) if (fcmp(key, b + i * width) == 0) return (void *)(b + i * width);
    return NULL;
}

char *getenv(const char *name)
{
    char **e;
    size_t n = strlen(name);
    if (!environ) return NULL;
    for (e = environ; *e; e++)
        if (strnicmp(*e, name, n) == 0 && (*e)[n] == '=') return *e + n + 1;
    return NULL;
}

int putenv(const char *name)
{
    char **e, **ne;
    int n = 0;
    const char *eq = strchr(name, '=');
    size_t len;
    if (!eq) return -1;
    len = (size_t)(eq - name) + 1;
    for (e = environ; e && *e; e++, n++)
        if (strnicmp(*e, name, len) == 0) { *e = (char *)name; return 0; }
    ne = (char **)malloc((n + 2) * sizeof(char *));
    if (!ne) return -1;
    if (n) memcpy(ne, environ, n * sizeof(char *));
    ne[n] = (char *)name;
    ne[n + 1] = NULL;
    environ = ne;
    return 0;
}


unsigned _rotl(unsigned v, int c) { c &= 15; return (v << c) | (v >> (16 - c)); }
unsigned _rotr(unsigned v, int c) { c &= 15; return (v >> c) | (v << (16 - c)); }
unsigned long _lrotl(unsigned long v, int c) { c &= 31; return (v << c) | (v >> (32 - c)); }
unsigned long _lrotr(unsigned long v, int c) { c &= 31; return (v >> c) | (v << (32 - c)); }

char *gcvt(double value, int ndec, char *buf) { sprintf(buf, "%.*g", ndec, value); return buf; }

static char *_cvt(double value, int ndig, int *dec, int *sign, int fflag)
{
    static char buf[64];
    char tmp[400];
    char *p, *q;
    int i;
    if (ndig < 0) ndig = 0;
    if (ndig > 40) ndig = 40;
    *sign = value < 0;
    if (value < 0) value = -value;
    if (fflag) sprintf(tmp, "%.*f", ndig, value);
    else sprintf(tmp, "%.*e", ndig > 0 ? ndig - 1 : 0, value);
    q = buf;
    if (fflag) {
        p = tmp;
        *dec = 0;
        while (*p && *p != '.') { *dec += 1; p++; }
        for (p = tmp; *p; p++) if (*p != '.') *q++ = *p;
        *q = 0;
        /* strip leading zeros */
        p = buf;
        while (*p == '0' && p[1]) { p++; (*dec)--; }
        return p;
    }
    for (p = tmp; *p && *p != 'e'; p++) if (*p != '.') *q++ = *p;
    *q = 0;
    i = atoi(p + 1);
    *dec = value == 0.0 ? 0 : i + 1;
    return buf;
}
char *ecvt(double value, int ndig, int *dec, int *sign) { return _cvt(value, ndig, dec, sign, 0); }
char *fcvt(double value, int ndig, int *dec, int *sign) { return _cvt(value, ndig, dec, sign, 1); }
