/* string.h - RetroC (Turbo C compatible) */
#ifndef __STRING_H
#define __STRING_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef _SIZE_T
#define _SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
#ifndef NULL
#if defined(__WIN64__)
#define NULL 0LL
#elif defined(__TINY__) || defined(__SMALL__) || defined(__MEDIUM__)
#define NULL 0
#else
#define NULL 0L
#endif
#endif
void *memccpy(void *dest, const void *src, int c, size_t n);
void *memchr(const void *s, int c, size_t n);
int memcmp(const void *s1, const void *s2, size_t n);
void *memcpy(void *dest, const void *src, size_t n);
int memicmp(const void *s1, const void *s2, size_t n);
void *memmove(void *dest, const void *src, size_t n);
void *memset(void *s, int c, size_t n);
void movedata(unsigned srcseg, unsigned srcoff, unsigned dstseg, unsigned dstoff, size_t n);
char *stpcpy(char *dest, const char *src);
char *strcat(char *dest, const char *src);
char *strchr(const char *s, int c);
int strcmp(const char *s1, const char *s2);
int strcmpi(const char *s1, const char *s2);
int strcoll(const char *s1, const char *s2);
char *strcpy(char *dest, const char *src);
size_t strcspn(const char *s1, const char *s2);
char *strdup(const char *s);
char *strerror(int errnum);
char *_strerror(const char *s);
int stricmp(const char *s1, const char *s2);
size_t strlen(const char *s);
char *strlwr(char *s);
char *strncat(char *dest, const char *src, size_t maxlen);
int strncmp(const char *s1, const char *s2, size_t maxlen);
int strncmpi(const char *s1, const char *s2, size_t n);
char *strncpy(char *dest, const char *src, size_t maxlen);
int strnicmp(const char *s1, const char *s2, size_t maxlen);
char *strnset(char *s, int ch, size_t n);
char *strpbrk(const char *s1, const char *s2);
char *strrchr(const char *s, int c);
char *strrev(char *s);
char *strset(char *s, int ch);
size_t strspn(const char *s1, const char *s2);
char *strstr(const char *s1, const char *s2);
char *strtok(char *s1, const char *s2);
char *strupr(char *s);
size_t strxfrm(char *s1, const char *s2, size_t n);
/* far versions (Borland C++) */
void far *_fmemccpy(void far *dest, const void far *src, int c, size_t n);
void far *_fmemchr(const void far *s, int c, size_t n);
int _fmemcmp(const void far *s1, const void far *s2, size_t n);
void far *_fmemcpy(void far *dest, const void far *src, size_t n);
int _fmemicmp(const void far *s1, const void far *s2, size_t n);
void far *_fmemmove(void far *dest, const void far *src, size_t n);
void far *_fmemset(void far *s, int c, size_t n);
char far *_fstrcat(char far *dest, const char far *src);
char far *_fstrchr(const char far *s, int c);
int _fstrcmp(const char far *s1, const char far *s2);
char far *_fstrcpy(char far *dest, const char far *src);
size_t _fstrcspn(const char far *s1, const char far *s2);
char far *_fstrdup(const char far *s);
int _fstricmp(const char far *s1, const char far *s2);
size_t _fstrlen(const char far *s);
char far *_fstrlwr(char far *s);
char far *_fstrncat(char far *dest, const char far *src, size_t maxlen);
int _fstrncmp(const char far *s1, const char far *s2, size_t maxlen);
char far *_fstrncpy(char far *dest, const char far *src, size_t maxlen);
int _fstrnicmp(const char far *s1, const char far *s2, size_t maxlen);
char far *_fstrpbrk(const char far *s1, const char far *s2);
char far *_fstrrchr(const char far *s, int c);
char far *_fstrrev(char far *s);
char far *_fstrset(char far *s, int ch);
size_t _fstrspn(const char far *s1, const char far *s2);
char far *_fstrstr(const char far *s1, const char far *s2);
char far *_fstrtok(char far *s1, const char far *s2);
char far *_fstrupr(char far *s);
#ifdef __cplusplus
}
#endif
#endif
