/* stdlib.h - RetroC (Turbo C compatible) */
#ifndef __STDLIB_H
#define __STDLIB_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef _SIZE_T
#define _SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
#ifndef _DIV_T
#define _DIV_T
typedef struct { int quot; int rem; } div_t;
typedef struct { long quot; long rem; } ldiv_t;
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
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 0x7FFF
#define MB_CUR_MAX 1

typedef void (*atexit_t)(void);

void abort(void);
int abs(int x);
int atexit(atexit_t func);
double atof(const char *s);
int atoi(const char *s);
long atol(const char *s);
void *bsearch(const void *key, const void *base, size_t nelem, size_t width, int (*fcmp)(const void *, const void *));
void *calloc(size_t nitems, size_t size);
div_t div(int numer, int denom);
char *ecvt(double value, int ndig, int *dec, int *sign);
void exit(int status);
void _exit(int status);
char *fcvt(double value, int ndig, int *dec, int *sign);
void free(void *block);
char *gcvt(double value, int ndec, char *buf);
char *getenv(const char *name);
char *itoa(int value, char *string, int radix);
long labs(long x);
ldiv_t ldiv(long numer, long denom);
unsigned long _lrotl(unsigned long val, int count);
unsigned long _lrotr(unsigned long val, int count);
char *ltoa(long value, char *string, int radix);
void *malloc(size_t size);
int putenv(const char *name);
void qsort(void *base, size_t nelem, size_t width, int (*fcmp)(const void *, const void *));
int rand(void);
void *realloc(void *block, size_t size);
unsigned _rotl(unsigned value, int count);
unsigned _rotr(unsigned value, int count);
void srand(unsigned seed);
double strtod(const char *s, char **endptr);
long strtol(const char *s, char **endptr, int radix);
unsigned long strtoul(const char *s, char **endptr, int radix);
void swab(char *from, char *to, int nbytes);
int system(const char *command);
char *ultoa(unsigned long value, char *string, int radix);

extern int errno;
extern int _doserrno;
extern char **environ;
extern unsigned char _osmajor;
extern unsigned char _osminor;
extern unsigned _psp;
extern unsigned _version;
extern int _argc;
extern char **_argv;
extern char *sys_errlist[];
extern int sys_nerr;
extern unsigned _stklen;

#define max(a, b) (((a) > (b)) ? (a) : (b))
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define random(num) (rand() % (num))
#define randomize() srand((unsigned)time(NULL))
long time(long *timer);
#ifdef __cplusplus
}
#endif
#endif
