/* new.h - RetroC (Borland C++ compatible) */
#ifndef __NEW_H
#define __NEW_H
#include <_defs.h>
#ifndef _SIZE_T
#define _SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
typedef void (*_PNH)();
extern _PNH _new_handler;
_PNH set_new_handler(_PNH handler);
void *operator new(size_t size);
void operator delete(void *p);
inline void *operator new(size_t, void *where) { return where; }
#endif
