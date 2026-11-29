/* scanf.c - formatted input engine */
#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <conio.h>

typedef int (*__getfn)(void *arg);
typedef void (*__ungetfn)(int c, void *arg);

int __vscanner(__getfn get, __ungetfn unget, void *arg, const char *fmt, va_list ap)
{
    int assigned = 0, nread = 0, c = 0, started = 0;
    while (*fmt) {
        int suppress = 0, width = 0, size = 0;
        if (isspace((unsigned char)*fmt)) {
            while (isspace((unsigned char)*fmt)) fmt++;
            for (;;) { c = get(arg); if (c == EOF) break; nread++; if (!isspace(c)) { unget(c, arg); nread--; break; } }
            continue;
        }
        if (*fmt != '%' || fmt[1] == '%') {
            if (*fmt == '%') fmt++;
            c = get(arg);
            if (c == EOF) return started ? assigned : EOF;
            nread++;
            if (c != (unsigned char)*fmt) { unget(c, arg); return assigned; }
            fmt++;
            continue;
        }
        fmt++;
        if (*fmt == '*') { suppress = 1; fmt++; }
        while (isdigit((unsigned char)*fmt)) width = width * 10 + (*fmt++ - '0');
        while (*fmt == 'h' || *fmt == 'l' || *fmt == 'L' || *fmt == 'F' || *fmt == 'N') {
#if defined(__WIN64__)
            if (*fmt == 'l' && size == 'l') size = 'q';
            else
#endif
            if (*fmt == 'h' || *fmt == 'l' || *fmt == 'L') size = *fmt;
            fmt++;
        }
        if (*fmt == 'n') {
            if (!suppress) { if (size == 'l') *va_arg(ap, long *) = nread; else *va_arg(ap, int *) = nread; }
            fmt++;
            continue;
        }
        if (*fmt != 'c' && *fmt != '[') {
            for (;;) { c = get(arg); if (c == EOF) return started ? assigned : EOF; nread++; if (!isspace(c)) break; }
            unget(c, arg); nread--;
        }
        if (width == 0) width = (*fmt == 'c') ? 1 : 32767;
        switch (*fmt) {
        case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': case 'D': case 'U': {
            char buf[40];
            int k = 0, base = 10, conv = *fmt;
            unsigned long v;
            if (conv == 'D' || conv == 'U') size = 'l';
            if (conv == 'o') base = 8;
            else if (conv == 'x' || conv == 'X') base = 16;
            else if (conv == 'i') base = 0;
            c = get(arg); nread++;
            if ((c == '-' || c == '+') && width > 0) { buf[k++] = (char)c; width--; c = get(arg); nread++; }
            if (base == 0 || base == 16) {
                if (c == '0' && width > 0) {
                    buf[k++] = '0'; width--; c = get(arg); nread++;
                    if ((c == 'x' || c == 'X') && width > 0) { buf[k++] = (char)c; width--; c = get(arg); nread++; if (base == 0) base = 16; }
                    else if (base == 0) base = 8;
                }
                if (base == 0) base = 10;
            }
            while (c != EOF && width > 0 && k < 38) {
                int d;
                if (isdigit(c)) d = c - '0';
                else if (isalpha(c)) d = tolower(c) - 'a' + 10;
                else break;
                if (d >= base) break;
                buf[k++] = (char)c; width--;
                c = get(arg); nread++;
            }
            if (c != EOF) { unget(c, arg); }
            nread--;
            buf[k] = 0;
            if (k == 0 || ((buf[0] == '-' || buf[0] == '+') && k == 1)) return started ? assigned : (c == EOF ? EOF : assigned);
            started = 1;
            v = strtoul(buf, NULL, base);
            if (!suppress) {
#if defined(__WIN64__)
                if (size == 'q' || size == 'L') {
                    unsigned long long q = 0;
                    int j = (buf[0] == '-' || buf[0] == '+') ? 1 : 0;
                    if (base == 16 && buf[j] == '0' && (buf[j + 1] == 'x' || buf[j + 1] == 'X')) j += 2;
                    for (; buf[j]; j++) q = q * base + (isdigit(buf[j]) ? buf[j] - '0' : tolower(buf[j]) - 'a' + 10);
                    if (buf[0] == '-') q = -q;
                    *va_arg(ap, long long *) = (long long)q;
                } else
#endif
                if (size == 'l') *va_arg(ap, long *) = (long)v;
                else if (size == 'h') *va_arg(ap, short *) = (short)v;
                else *va_arg(ap, int *) = (int)v;
                assigned++;
            }
            break;
        }
        case 'e': case 'f': case 'g': case 'E': case 'G': {
            char buf[64];
            int k = 0, sawdig = 0;
            double v;
            c = get(arg); nread++;
            if ((c == '-' || c == '+') && width > 0) { buf[k++] = (char)c; width--; c = get(arg); nread++; }
            while (c != EOF && width > 0 && k < 60 && isdigit(c)) { buf[k++] = (char)c; width--; sawdig = 1; c = get(arg); nread++; }
            if (c == '.' && width > 0 && k < 60) {
                buf[k++] = '.'; width--; c = get(arg); nread++;
                while (c != EOF && width > 0 && k < 60 && isdigit(c)) { buf[k++] = (char)c; width--; sawdig = 1; c = get(arg); nread++; }
            }
            if (sawdig && (c == 'e' || c == 'E') && width > 0 && k < 60) {
                buf[k++] = (char)c; width--; c = get(arg); nread++;
                if ((c == '-' || c == '+') && width > 0) { buf[k++] = (char)c; width--; c = get(arg); nread++; }
                while (c != EOF && width > 0 && k < 60 && isdigit(c)) { buf[k++] = (char)c; width--; c = get(arg); nread++; }
            }
            if (c != EOF) unget(c, arg);
            nread--;
            buf[k] = 0;
            if (!sawdig) return started ? assigned : (c == EOF ? EOF : assigned);
            started = 1;
            v = strtod(buf, NULL);
            if (!suppress) {
                if (size == 'l') *va_arg(ap, double *) = v;
                else if (size == 'L') *va_arg(ap, long double *) = v;
                else *va_arg(ap, float *) = (float)v;
                assigned++;
            }
            break;
        }
        case 's': {
            char *p = suppress ? NULL : va_arg(ap, char *);
            int any = 0;
            c = get(arg); nread++;
            while (c != EOF && !isspace(c) && width > 0) { if (p) *p++ = (char)c; any = 1; width--; c = get(arg); nread++; }
            if (c != EOF) unget(c, arg);
            nread--;
            if (!any) return started ? assigned : EOF;
            started = 1;
            if (p) { *p = 0; assigned++; }
            break;
        }
        case 'c': {
            char *p = suppress ? NULL : va_arg(ap, char *);
            int any = 0;
            while (width > 0) {
                c = get(arg);
                if (c == EOF) break;
                nread++;
                if (p) *p++ = (char)c;
                any = 1;
                width--;
            }
            if (!any) return started ? assigned : EOF;
            started = 1;
            if (p) assigned++;
            break;
        }
        case '[': {
            char set[256];
            int neg = 0, any = 0, i;
            char *p;
            fmt++;
            if (*fmt == '^') { neg = 1; fmt++; }
            for (i = 0; i < 256; i++) set[i] = 0;
            if (*fmt == ']') { set[']'] = 1; fmt++; }
            while (*fmt && *fmt != ']') {
                if (fmt[1] == '-' && fmt[2] && fmt[2] != ']') {
                    int a = (unsigned char)fmt[0], b = (unsigned char)fmt[2];
                    for (i = a; i <= b; i++) set[i] = 1;
                    fmt += 3;
                } else set[(unsigned char)*fmt++] = 1;
            }
            p = suppress ? NULL : va_arg(ap, char *);
            c = get(arg); nread++;
            while (c != EOF && width > 0 && (set[c] != 0) != neg) { if (p) *p++ = (char)c; any = 1; width--; c = get(arg); nread++; }
            if (c != EOF) unget(c, arg);
            nread--;
            if (!any) return started ? assigned : (c == EOF ? EOF : assigned);
            started = 1;
            if (p) { *p = 0; assigned++; }
            break;
        }
        case 'p': {
            char buf[10];
            int k = 0;
            c = get(arg); nread++;
            while (c != EOF && isxdigit(c) && k < 8) { buf[k++] = (char)c; c = get(arg); nread++; }
            if (c != EOF) unget(c, arg);
            nread--;
            buf[k] = 0;
            if (!k) return assigned;
            if (!suppress) { *va_arg(ap, void **) = (void *)(unsigned)strtoul(buf, NULL, 16); assigned++; }
            break;
        }
        default:
            return assigned;
        }
        fmt++;
    }
    return assigned;
}

static int __getfile(void *arg) { return _fgetc((FILE *)arg); }
static void __ungetfile(int c, void *arg) { ungetc(c, (FILE *)arg); }
static int __getstr(void *arg) { unsigned char **pp = (unsigned char **)arg; if (!**pp) return EOF; return *(*pp)++; }
static void __ungetstr(int c, void *arg) { char **pp = (char **)arg; if (c != EOF) (*pp)--; }

int vfscanf(FILE *fp, const char *fmt, va_list ap) { return __vscanner(__getfile, __ungetfile, fp, fmt, ap); }
int vscanf(const char *fmt, va_list ap) { return __vscanner(__getfile, __ungetfile, stdin, fmt, ap); }
int vsscanf(const char *s, const char *fmt, va_list ap) { const char *p = s; return __vscanner(__getstr, __ungetstr, &p, fmt, ap); }

int scanf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    return __vscanner(__getfile, __ungetfile, stdin, fmt, ap);
}

int fscanf(FILE *fp, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    return __vscanner(__getfile, __ungetfile, fp, fmt, ap);
}

int sscanf(const char *s, const char *fmt, ...)
{
    va_list ap;
    const char *p = s;
    va_start(ap, fmt);
    return __vscanner(__getstr, __ungetstr, &p, fmt, ap);
}

static int __getcon(void *arg) { (void)arg; return getche(); }
static void __ungetcon(int c, void *arg) { (void)arg; ungetch(c); }

int cscanf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    return __vscanner(__getcon, __ungetcon, 0, fmt, ap);
}
