/* fstring.c - far string and memory functions (Borland C++ _f... family) */
#include <string.h>
#include <ctype.h>
#include <alloc.h>

size_t _fstrlen(const char far *s) { const char far *p = s; while (*p) p++; return (size_t)(p - s); }
char far *_fstrcpy(char far *d, const char far *s) { char far *r = d; while ((*d++ = *s++) != 0) ; return r; }
char far *_fstrncpy(char far *d, const char far *s, size_t n) { char far *r = d; while (n && (*d = *s) != 0) { d++; s++; n--; } while (n--) *d++ = 0; return r; }
char far *_fstrcat(char far *d, const char far *s) { char far *r = d; while (*d) d++; while ((*d++ = *s++) != 0) ; return r; }
char far *_fstrncat(char far *d, const char far *s, size_t n) { char far *r = d; while (*d) d++; while (n-- && *s) *d++ = *s++; *d = 0; return r; }
int _fstrcmp(const char far *a, const char far *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
int _fstrncmp(const char far *a, const char far *b, size_t n) { while (n && *a && *a == *b) { a++; b++; n--; } return n ? (unsigned char)*a - (unsigned char)*b : 0; }
int _fstricmp(const char far *a, const char far *b)
{
    int ca, cb;
    do { ca = tolower((unsigned char)*a++); cb = tolower((unsigned char)*b++); } while (ca && ca == cb);
    return ca - cb;
}
int _fstrnicmp(const char far *a, const char far *b, size_t n)
{
    int ca = 0, cb = 0;
    while (n--) { ca = tolower((unsigned char)*a++); cb = tolower((unsigned char)*b++); if (!ca || ca != cb) break; }
    return ca - cb;
}
char far *_fstrchr(const char far *s, int c) { for (; *s; s++) if (*s == (char)c) return (char far *)s; return (char)c == 0 ? (char far *)s : 0; }
char far *_fstrrchr(const char far *s, int c) { const char far *r = 0; do { if (*s == (char)c) r = s; } while (*s++); return (char far *)r; }
size_t _fstrspn(const char far *s, const char far *set) { const char far *p = s; while (*p && _fstrchr(set, *p)) p++; return (size_t)(p - s); }
size_t _fstrcspn(const char far *s, const char far *set) { const char far *p = s; while (*p && !_fstrchr(set, *p)) p++; return (size_t)(p - s); }
char far *_fstrpbrk(const char far *s, const char far *set) { for (; *s; s++) if (_fstrchr(set, *s)) return (char far *)s; return 0; }
char far *_fstrstr(const char far *s, const char far *f)
{
    size_t n = _fstrlen(f);
    if (!n) return (char far *)s;
    for (; *s; s++) if (*s == *f && _fstrncmp(s, f, n) == 0) return (char far *)s;
    return 0;
}
char far *_fstrtok(char far *s, const char far *delim)
{
    static char far *save;
    char far *tok;
    if (s) save = s;
    if (!save) return 0;
    save += _fstrspn(save, delim);
    if (!*save) { save = 0; return 0; }
    tok = save;
    save += _fstrcspn(save, delim);
    if (*save) *save++ = 0; else save = 0;
    return tok;
}
char far *_fstrdup(const char far *s) { char far *p = (char far *)farmalloc(_fstrlen(s) + 1); if (p) _fstrcpy(p, s); return p; }
char far *_fstrupr(char far *s) { char far *p = s; for (; *p; p++) *p = (char)toupper((unsigned char)*p); return s; }
char far *_fstrlwr(char far *s) { char far *p = s; for (; *p; p++) *p = (char)tolower((unsigned char)*p); return s; }
char far *_fstrrev(char far *s)
{
    char far *a = s, far *b = s + _fstrlen(s) - 1, t;
    while (a < b) { t = *a; *a++ = *b; *b-- = t; }
    return s;
}
char far *_fstrset(char far *s, int c) { char far *p = s; while (*p) *p++ = (char)c; return s; }

#if defined(__WIN64__)
void far *_fmemcpy(void far *d, const void far *s, size_t n) { return memcpy(d, s, n); }
void far *_fmemset(void far *s, int c, size_t n) { return memset(s, c, n); }
void far *_fmemmove(void far *d, const void far *s, size_t n) { return memmove(d, s, n); }
#else
void far *_fmemcpy(void far *d, const void far *s, size_t n)
{
    asm push ds
    asm les di, d
    asm lds si, s
    asm mov cx, n
    asm cld
    asm rep movsb
    asm pop ds
    return d;
}
void far *_fmemmove(void far *d, const void far *s, size_t n)
{
    char far *dp = (char far *)d;
    const char far *sp = (const char far *)s;
    if (((unsigned)((unsigned long)(void far *)(dp) >> 16)) != ((unsigned)((unsigned long)(void far *)(sp) >> 16)) || dp <= sp || dp >= sp + n) return _fmemcpy(d, s, n);
    dp += n; sp += n;
    while (n--) *--dp = *--sp;
    return d;
}
void far *_fmemset(void far *s, int c, size_t n)
{
    asm les di, s
    asm mov cx, n
    asm mov al, byte ptr c
    asm cld
    asm rep stosb
    return s;
}
#endif
int _fmemcmp(const void far *a, const void far *b, size_t n)
{
    const unsigned char far *p = (const unsigned char far *)a, far *q = (const unsigned char far *)b;
    for (; n; n--, p++, q++) if (*p != *q) return *p - *q;
    return 0;
}
int _fmemicmp(const void far *a, const void far *b, size_t n)
{
    const unsigned char far *p = (const unsigned char far *)a, far *q = (const unsigned char far *)b;
    for (; n; n--, p++, q++) { int x = tolower(*p), y = tolower(*q); if (x != y) return x - y; }
    return 0;
}
void far *_fmemchr(const void far *s, int c, size_t n)
{
    const unsigned char far *p = (const unsigned char far *)s;
    for (; n; n--, p++) if (*p == (unsigned char)c) return (void far *)p;
    return 0;
}
void far *_fmemccpy(void far *d, const void far *s, int c, size_t n)
{
    unsigned char far *dp = (unsigned char far *)d;
    const unsigned char far *sp = (const unsigned char far *)s;
    while (n--) { if ((*dp++ = *sp++) == (unsigned char)c) return dp; }
    return 0;
}
