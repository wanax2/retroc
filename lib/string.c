/* string.c - string and memory functions */
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <_rtl.h>

size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++) != 0) ; return r; }
char *stpcpy(char *d, const char *s) { while ((*d = *s++) != 0) d++; return d; }
char *strncpy(char *d, const char *s, size_t n) { char *r = d; while (n && (*d = *s) != 0) { d++; s++; n--; } while (n--) *d++ = 0; return r; }
char *strcat(char *d, const char *s) { char *r = d; while (*d) d++; while ((*d++ = *s++) != 0) ; return r; }
char *strncat(char *d, const char *s, size_t n) { char *r = d; while (*d) d++; while (n-- && *s) *d++ = *s++; *d = 0; return r; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n) { while (n && *a && *a == *b) { a++; b++; n--; } return n ? (unsigned char)*a - (unsigned char)*b : 0; }
int stricmp(const char *a, const char *b)
{
    int ca, cb;
    do { ca = tolower((unsigned char)*a++); cb = tolower((unsigned char)*b++); } while (ca && ca == cb);
    return ca - cb;
}
int strcmpi(const char *a, const char *b) { return stricmp(a, b); }
int strnicmp(const char *a, const char *b, size_t n)
{
    int ca = 0, cb = 0;
    while (n--) { ca = tolower((unsigned char)*a++); cb = tolower((unsigned char)*b++); if (!ca || ca != cb) break; }
    return ca - cb;
}
int strncmpi(const char *a, const char *b, size_t n) { return strnicmp(a, b, n); }
int strcoll(const char *a, const char *b) { return strcmp(a, b); }
size_t strxfrm(char *d, const char *s, size_t n) { size_t l = strlen(s); if (n) strncpy(d, s, n); return l; }
char *strchr(const char *s, int c) { for (; *s; s++) if (*s == (char)c) return (char *)s; return (char)c == 0 ? (char *)s : NULL; }
char *strrchr(const char *s, int c) { const char *r = NULL; do { if (*s == (char)c) r = s; } while (*s++); return (char *)r; }
size_t strspn(const char *s, const char *set) { const char *p = s; while (*p && strchr(set, *p)) p++; return (size_t)(p - s); }
size_t strcspn(const char *s, const char *set) { const char *p = s; while (*p && !strchr(set, *p)) p++; return (size_t)(p - s); }
char *strpbrk(const char *s, const char *set) { for (; *s; s++) if (strchr(set, *s)) return (char *)s; return NULL; }
char *strstr(const char *s, const char *f)
{
    size_t n = strlen(f);
    if (!n) return (char *)s;
    for (; *s; s++) if (*s == *f && strncmp(s, f, n) == 0) return (char *)s;
    return NULL;
}
char *strtok(char *s, const char *delim)
{
    static char *save;
    char *tok;
    if (s) save = s;
    if (!save) return NULL;
    save += strspn(save, delim);
    if (!*save) { save = NULL; return NULL; }
    tok = save;
    save += strcspn(save, delim);
    if (*save) *save++ = 0; else save = NULL;
    return tok;
}
char *strdup(const char *s) { char *p = (char *)malloc(strlen(s) + 1); if (p) strcpy(p, s); return p; }
char *strupr(char *s) { char *p = s; for (; *p; p++) *p = (char)toupper((unsigned char)*p); return s; }
char *strlwr(char *s) { char *p = s; for (; *p; p++) *p = (char)tolower((unsigned char)*p); return s; }
char *strrev(char *s)
{
    char *a = s, *b = s + strlen(s) - 1, t;
    while (a < b) { t = *a; *a++ = *b; *b-- = t; }
    return s;
}
char *strset(char *s, int c) { char *p = s; while (*p) *p++ = (char)c; return s; }
char *strnset(char *s, int c, size_t n) { char *p = s; while (n-- && *p) *p++ = (char)c; return s; }

#if defined(__WIN64__)
void *memcpy(void *d, const void *s, size_t n)
{
    char *dp = (char *)d;
    const char *sp = (const char *)s;
    while (n--) *dp++ = *sp++;
    return d;
}
void *memset(void *s, int c, size_t n)
{
    char *p = (char *)s;
    while (n--) *p++ = (char)c;
    return s;
}
#else
void *memcpy(void *d, const void *s, size_t n)
{
    asm push ds
    LOADES(di, d);
    LOADDS(si, s);
    asm mov cx, n
    asm cld
    asm rep movsb
    asm pop ds
    return d;
}
void *memset(void *s, int c, size_t n)
{
    LOADES(di, s);
    asm mov cx, n
    asm mov al, byte ptr c
    asm cld
    asm rep stosb
    return s;
}
#endif
void *memmove(void *d, const void *s, size_t n)
{
    char *dp = (char *)d;
    const char *sp = (const char *)s;
    if (dp <= sp || dp >= sp + n) return memcpy(d, s, n);
    dp += n; sp += n;
    while (n--) *--dp = *--sp;
    return d;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a, *q = (const unsigned char *)b;
    for (; n; n--, p++, q++) if (*p != *q) return *p - *q;
    return 0;
}
int memicmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a, *q = (const unsigned char *)b;
    for (; n; n--, p++, q++) { int x = tolower(*p), y = tolower(*q); if (x != y) return x - y; }
    return 0;
}
void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p;
    return NULL;
}
void *memccpy(void *d, const void *s, int c, size_t n)
{
    unsigned char *dp = (unsigned char *)d;
    const unsigned char *sp = (const unsigned char *)s;
    while (n--) { if ((*dp++ = *sp++) == (unsigned char)c) return dp; }
    return NULL;
}
void movedata(unsigned srcseg, unsigned srcoff, unsigned dstseg, unsigned dstoff, size_t n)
{
    char far *s = (char far *)(((unsigned long)srcseg << 16) | srcoff);
    char far *d = (char far *)(((unsigned long)dstseg << 16) | dstoff);
    while (n--) *d++ = *s++;
}
void swab(char *from, char *to, int n)
{
    char t;
    while (n > 1) { t = from[0]; to[0] = from[1]; to[1] = t; from += 2; to += 2; n -= 2; }
}
