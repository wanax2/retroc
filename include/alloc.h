/* alloc.h - RetroC (Turbo C compatible) */
#ifndef __ALLOC_H
#define __ALLOC_H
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
#define _HEAPEMPTY 1
#define _HEAPOK 2
#define _FREEENTRY 3
#define _USEDENTRY 4
#define _HEAPEND 5
#define _HEAPCORRUPT -1
struct heapinfo { void *ptr; unsigned int size; int in_use; };
int brk(void *addr);
void *calloc(size_t nitems, size_t size);
#if defined(__FARDATA__)
unsigned long coreleft(void);
#else
unsigned coreleft(void);
#endif
void free(void *block);
int heapcheck(void);
int heapwalk(struct heapinfo *hi);
void *malloc(size_t size);
void *realloc(void *block, size_t size);
void *sbrk(int incr);
unsigned long farcoreleft(void);
void far *farmalloc(unsigned long nbytes);
void far *farcalloc(unsigned long nunits, unsigned long unitsz);
void farfree(void far *block);
void far *farrealloc(void far *oldblock, unsigned long nbytes);
#ifdef __cplusplus
}
#endif
#endif
