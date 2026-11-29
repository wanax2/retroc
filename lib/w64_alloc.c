/* w64_alloc.c - heap functions on the Windows process heap */
#include <alloc.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#if defined(__WIN64__)
#include <_win64.h>

static HANDLE _heap;
#define HEAP (_heap ? _heap : (_heap = GetProcessHeap()))

void *malloc(size_t n) { void *p; if (!n) n = 1; p = HeapAlloc(HEAP, 0, n); if (!p) errno = ENOMEM; return p; }
void free(void *p) { if (p) HeapFree(HEAP, 0, p); }
void *calloc(size_t n, size_t sz) { void *p = HeapAlloc(HEAP, 8, n * sz ? n * sz : 1); if (!p) errno = ENOMEM; return p; }
void *realloc(void *p, size_t n)
{
    if (!p) return malloc(n);
    if (!n) { free(p); return NULL; }
    p = HeapReAlloc(HEAP, 0, p, n);
    if (!p) errno = ENOMEM;
    return p;
}
unsigned coreleft(void) { return 0xFFF0; }
int heapcheck(void) { return _HEAPOK; }
int heapwalk(struct heapinfo *hi) { (void)hi; return _HEAPEND; }
void *sbrk(int incr) { (void)incr; errno = ENOMEM; return (void *)-1; }
int brk(void *addr) { (void)addr; errno = ENOMEM; return -1; }

void far *farmalloc(unsigned long n) { return malloc((size_t)n); }
void far *farcalloc(unsigned long n, unsigned long sz) { return calloc((size_t)n, (size_t)sz); }
void farfree(void far *p) { free(p); }
void far *farrealloc(void far *p, unsigned long n) { return realloc(p, (size_t)n); }
unsigned long farcoreleft(void) { return 0x7FFFFFFFUL; }
int allocmem(unsigned size, unsigned *segp) { (void)size; (void)segp; errno = ENOMEM; return 0; }
int freemem(unsigned segx) { (void)segx; return -1; }
int setblock(unsigned segx, unsigned newsize) { (void)segx; (void)newsize; return 0; }
#endif
