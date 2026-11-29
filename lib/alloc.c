/* alloc.c - near heap (inside DGROUP, between BSS and stack) and DOS far heap */
#include <alloc.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <dos.h>

#if !defined(__WIN64__)

#if !defined(__FARDATA__)
extern char _end;                 /* end of BSS, provided by the linker */
static char *_heapbase;
static char *_heaptop;            /* current break */

#define USED 1
#define HSIZE(p) (*(unsigned *)(p) & ~USED)
#define HUSED(p) (*(unsigned *)(p) & USED)
#define MARGIN 512

static unsigned _heaplimit(void)
{
    extern unsigned _stklen;
    unsigned sp = _SP;
    unsigned lim = 0xFFFE - _stklen;
    if (sp - MARGIN < lim) lim = sp - MARGIN;
    return lim;
}

static void _heapinit(void)
{
    unsigned b = (unsigned)&_end;
    b = (b + 1) & ~1;
    _heapbase = _heaptop = (char *)b;
}

void *sbrk(int incr)
{
    char *old;
    if (!_heapbase) _heapinit();
    old = _heaptop;
    if (incr > 0 && (unsigned)_heaptop + (unsigned)incr > _heaplimit()) { errno = ENOMEM; return (void *)-1; }
    if (incr > 0 && (unsigned)_heaptop + (unsigned)incr < (unsigned)_heaptop) { errno = ENOMEM; return (void *)-1; }
    _heaptop += incr;
    return old;
}

int brk(void *addr)
{
    if (!_heapbase) _heapinit();
    if ((unsigned)addr > _heaplimit() || (char *)addr < _heapbase) { errno = ENOMEM; return -1; }
    _heaptop = (char *)addr;
    return 0;
}

void *malloc(size_t n)
{
    char *p, *q;
    unsigned need, sz;
    if (!_heapbase) _heapinit();
    if (n == 0 || n > 0xFFF0) return NULL;
    need = ((n + 1) & ~1) + 2;
    if (need < 4) need = 4;
    for (p = _heapbase; p < _heaptop; p += HSIZE(p)) {
        if (HUSED(p)) continue;
        /* coalesce following free blocks */
        for (q = p + HSIZE(p); q < _heaptop && !HUSED(q); q = p + HSIZE(p))
            *(unsigned *)p = HSIZE(p) + HSIZE(q);
        sz = HSIZE(p);
        if (p + sz >= _heaptop) {
            /* free block at the end: give it back to the break and allocate fresh */
            _heaptop = p;
            break;
        }
        if (sz >= need) {
            if (sz - need >= 6) {
                *(unsigned *)(p + need) = sz - need;
                *(unsigned *)p = need | USED;
            } else *(unsigned *)p = sz | USED;
            return p + 2;
        }
    }
    p = (char *)sbrk(need);
    if (p == (char *)-1) return NULL;
    *(unsigned *)p = need | USED;
    return p + 2;
}

void free(void *block)
{
    char *p;
    if (!block) return;
    p = (char *)block - 2;
    *(unsigned *)p &= ~USED;
    if (p + HSIZE(p) == _heaptop) _heaptop = p;
}

void *calloc(size_t nitems, size_t size)
{
    unsigned long total = (unsigned long)nitems * size;
    void *p;
    if (total > 0xFFF0UL) return NULL;
    p = malloc((size_t)total);
    if (p) memset(p, 0, (size_t)total);
    return p;
}

void *realloc(void *block, size_t size)
{
    char *p, *q, *n;
    unsigned need, cur;
    if (!block) return malloc(size);
    if (!size) { free(block); return NULL; }
    p = (char *)block - 2;
    cur = HSIZE(p);
    need = ((size + 1) & ~1) + 2;
    if (need < 4) need = 4;
    if (need <= cur) return block;
    /* try to grow in place */
    q = p + cur;
    if (q == _heaptop) {
        if (sbrk(need - cur) != (void *)-1) { *(unsigned *)p = need | USED; return block; }
    } else {
        while (q < _heaptop && !HUSED(q)) { cur += HSIZE(q); q = p + cur; }
        if (cur >= need) {
            if (cur - need >= 6) { *(unsigned *)(p + need) = cur - need; cur = need; }
            *(unsigned *)p = cur | USED;
            return block;
        }
        *(unsigned *)p = cur | USED;
    }
    n = (char *)malloc(size);
    if (!n) return NULL;
    memcpy(n, block, HSIZE(p) - 2);
    free(block);
    return n;
}

unsigned coreleft(void)
{
    if (!_heapbase) _heapinit();
    return _heaplimit() - (unsigned)_heaptop;
}

int heapcheck(void)
{
    char *p;
    if (!_heapbase) return _HEAPEMPTY;
    for (p = _heapbase; p < _heaptop; p += HSIZE(p)) if (HSIZE(p) < 4) return _HEAPCORRUPT;
    return p == _heaptop ? _HEAPOK : _HEAPCORRUPT;
}

#endif /* !__FARDATA__ */

#if defined(__FARDATA__)
/* compact/large/huge: the default heap is the far heap */
void *malloc(size_t n) { return farmalloc((unsigned long)n); }
void free(void *block) { farfree(block); }
void *realloc(void *block, size_t size) { return farrealloc(block, (unsigned long)size); }
void *calloc(size_t nitems, size_t size)
{
    unsigned long total = (unsigned long)nitems * size;
    void *p;
    if (total > 0xFFF0UL) return NULL;
    p = farmalloc(total);
    if (p) memset(p, 0, (size_t)total);
    return p;
}
unsigned long coreleft(void) { return farcoreleft(); }
int heapcheck(void) { return _HEAPOK; }
int heapwalk(struct heapinfo *hi) { (void)hi; return _HEAPEND; }
#else
int heapwalk(struct heapinfo *hi)
{
    char *p;
    if (!_heapbase || _heapbase == _heaptop) return _HEAPEMPTY;
    p = hi->ptr ? (char *)hi->ptr - 2 + HSIZE((char *)hi->ptr - 2) : _heapbase;
    if (p >= _heaptop) return _HEAPEND;
    hi->ptr = p + 2;
    hi->size = HSIZE(p);
    hi->in_use = HUSED(p) ? 1 : 0;
    return HUSED(p) ? _USEDENTRY : _FREEENTRY;
}
#endif

/* ---------------- far heap
   Blocks are paragraph aligned and live above the program's stack. The heap grows by
   resizing the program's DOS memory block (INT 21h/4Ah). Each block starts with a
   4-byte header {unsigned paras; unsigned used}; user data begins at seg:0004. */
static unsigned _fhbase, _fhtop;       /* first heap paragraph, end of heap (exclusive) */

#define FHDR(seg) ((unsigned far *)MK_FP((seg), 0))

static int _fhinit(void)
{
    unsigned blocksize, cf;
    if (_fhbase) return 0;
    /* current size of our memory block: the MCB lives one paragraph below the PSP */
    blocksize = *(unsigned far *)MK_FP(_psp - 1, 3);
    _fhbase = _fhtop = _psp + blocksize;
    (void)cf;
    return 0;
}

static int _fhgrow(unsigned paras)
{
    unsigned newsize, cf;
    if ((unsigned long)_fhtop + paras > 0xFFFFUL) return -1;
    newsize = _fhtop + paras - _psp;
    _BX = newsize;
    _ES = _psp;
    _AH = 0x4A;
    __int__(0x21);
    cf = _FLAGS & 1;
    if (cf) return -1;
    _fhtop += paras;
    return 0;
}

void far *farmalloc(unsigned long nbytes)
{
    unsigned need, seg, sz;
    if (nbytes == 0 || nbytes > 0xFFFF0UL - 4) return 0;
    _fhinit();
    need = (unsigned)((nbytes + 4 + 15) >> 4);
    for (seg = _fhbase; seg < _fhtop; seg += FHDR(seg)[0]) {
        if (FHDR(seg)[1]) continue;
        /* coalesce following free blocks */
        while (seg + FHDR(seg)[0] < _fhtop && !FHDR(seg + FHDR(seg)[0])[1])
            FHDR(seg)[0] += FHDR(seg + FHDR(seg)[0])[0];
        sz = FHDR(seg)[0];
        if (seg + sz >= _fhtop) { _fhtop = seg; break; }     /* free tail: reuse via growth */
        if (sz >= need) {
            if (sz > need) { FHDR(seg + need)[0] = sz - need; FHDR(seg + need)[1] = 0; }
            FHDR(seg)[0] = need;
            FHDR(seg)[1] = 1;
            return MK_FP(seg, 4);
        }
    }
    seg = _fhtop;
    if (_fhgrow(need)) return 0;
    FHDR(seg)[0] = need;
    FHDR(seg)[1] = 1;
    return MK_FP(seg, 4);
}

void farfree(void far *block)
{
    unsigned seg;
    if (!block) return;
    seg = FP_SEG(block);
    FHDR(seg)[1] = 0;
    if (seg + FHDR(seg)[0] == _fhtop) {
        /* the heap ends with free space: trim back to the end of the last used block */
        unsigned s2, last = _fhbase;
        for (s2 = _fhbase; s2 < _fhtop; s2 += FHDR(s2)[0])
            if (FHDR(s2)[1]) last = s2 + FHDR(s2)[0];
        _fhtop = last;
        /* release the tail of the heap back to DOS */
        _BX = _fhtop - _psp;
        _ES = _psp;
        _AH = 0x4A;
        __int__(0x21);
    }
}

void far *farcalloc(unsigned long n, unsigned long sz)
{
    unsigned long total = n * sz, i;
    char far *p = (char far *)farmalloc(total);
    if (p) {
        unsigned seg = FP_SEG(p);
        for (i = 0; i < total; i++)
            *(char far *)MK_FP(seg + (unsigned)((i + 4) >> 4), (unsigned)((i + 4) & 15)) = 0;
    }
    return p;
}

void far *farrealloc(void far *block, unsigned long nbytes)
{
    unsigned seg, need, cur, nseg;
    unsigned long i, oldbytes;
    char far *n;
    if (!block) return farmalloc(nbytes);
    if (!nbytes) { farfree(block); return 0; }
    seg = FP_SEG(block);
    cur = FHDR(seg)[0];
    need = (unsigned)((nbytes + 4 + 15) >> 4);
    if (need <= cur) return block;
    /* grow in place at the end of the heap */
    if (seg + cur == _fhtop && _fhgrow(need - cur) == 0) { FHDR(seg)[0] = need; return block; }
    /* absorb following free blocks */
    while (seg + FHDR(seg)[0] < _fhtop && !FHDR(seg + FHDR(seg)[0])[1]) FHDR(seg)[0] += FHDR(seg + FHDR(seg)[0])[0];
    if (FHDR(seg)[0] >= need) {
        if (FHDR(seg)[0] > need) { FHDR(seg + need)[0] = FHDR(seg)[0] - need; FHDR(seg + need)[1] = 0; FHDR(seg)[0] = need; }
        return block;
    }
    n = (char far *)farmalloc(nbytes);
    if (!n) return 0;
    nseg = FP_SEG(n);
    oldbytes = ((unsigned long)cur << 4) - 4;
    for (i = 0; i < oldbytes; i++)
        *(char far *)MK_FP(nseg + (unsigned)((i + 4) >> 4), (unsigned)((i + 4) & 15)) =
            *(char far *)MK_FP(seg + (unsigned)((i + 4) >> 4), (unsigned)((i + 4) & 15));
    farfree(block);
    return n;
}

unsigned long farcoreleft(void)
{
    unsigned paras, maxp;
    _fhinit();
    /* largest size our block could grow to */
    _BX = 0xFFFF;
    _ES = _psp;
    _AH = 0x4A;
    __int__(0x21);
    maxp = _BX;
    paras = maxp - (_fhtop - _psp);
    return (unsigned long)paras << 4;
}

int allocmem(unsigned size, unsigned *segp)
{
    unsigned r, cf;
    _BX = size;
    _AH = 0x48;
    __int__(0x21);
    r = _AX;
    cf = _FLAGS & 1;
    if (cf) { _doserrno = r; return _BX; }
    *segp = r;
    return -1;
}

int freemem(unsigned segx)
{
    unsigned r, cf;
    _ES = segx;
    _AH = 0x49;
    __int__(0x21);
    r = _AX;
    cf = _FLAGS & 1;
    if (cf) { _doserrno = r; errno = ENOMEM; return -1; }
    return 0;
}

int setblock(unsigned segx, unsigned newsize)
{
    unsigned r, cf;
    _BX = newsize;
    _ES = segx;
    _AH = 0x4A;
    __int__(0x21);
    r = _AX;
    cf = _FLAGS & 1;
    if (cf) { _doserrno = r; return _BX; }
    return -1;
}

#endif /* !__WIN64__ */
