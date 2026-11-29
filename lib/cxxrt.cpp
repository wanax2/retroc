// cxxrt.cpp - C++ runtime support: operator new/delete, arrays of objects, pure virtual calls
#include <stdlib.h>
#include <stdio.h>
#include <io.h>
#include <new.h>

_PNH _new_handler = 0;

_PNH set_new_handler(_PNH handler)
{
    _PNH old = _new_handler;
    _new_handler = handler;
    return old;
}

void *operator new(size_t size)
{
    void *p;
    if (size == 0) size = 1;
    while ((p = malloc(size)) == 0) {
        if (!_new_handler) return 0;
        (*_new_handler)();
    }
    return p;
}

void operator delete(void *p)
{
    if (p) free(p);
}

// header in front of arrays of objects with destructors: the element count
#define VEC_HDR (sizeof(size_t) < 8 ? 2 * sizeof(size_t) : sizeof(size_t))

extern "C" {

void __rcc_vec_ctor(void *p, size_t size, size_t n, void (*ctor)(void *))
{
    char *q = (char *)p;
    size_t i;
    for (i = 0; i < n; i++, q += size) (*ctor)(q);
}

void __rcc_vec_dtor(void *p, size_t size, size_t n, void (*dtor)(void *))
{
    char *q = (char *)p + size * n;
    while (n-- > 0) {
        q -= size;
        (*dtor)(q);
    }
}

void *__rcc_vec_new(size_t n, size_t size, void (*ctor)(void *), int header)
{
    char *mem = (char *)operator new(n * size + (header ? VEC_HDR : 0));
    char *p;
    if (!mem) return 0;
    p = mem;
    if (header) {
        *(size_t *)mem = n;
        p = mem + VEC_HDR;
    }
    if (ctor) __rcc_vec_ctor(p, size, n, ctor);
    return p;
}

void __rcc_vec_delete(void *p, size_t size, void (*dtor)(void *))
{
    char *mem;
    if (!p) return;
    mem = (char *)p - VEC_HDR;
    __rcc_vec_dtor(p, size, *(size_t *)mem, dtor);
    operator delete(mem);
}

void __rcc_pure_virtual(void)
{
    _write(2, "Pure virtual function called\r\n", 30);
    abort();
}

}
