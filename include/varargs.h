#ifndef __VARARGS_H
#define __VARARGS_H
#include <_defs.h>
typedef void *va_list;
#define va_dcl va_list va_alist;
#define va_start(ap) ap = (va_list)&va_alist
#if defined(__WIN64__)
#define va_arg(ap, type) (*((sizeof(type) > 8 || (sizeof(type) & (sizeof(type) - 1))) ? *(type **)((*(char **)&(ap) += 8) - 8) : (type *)((*(char **)&(ap) += 8) - 8)))
#else
#define va_arg(ap, type) (*(type *)(((*(char **)&(ap)) += ((sizeof(type) + 1) & ~1)) - (((sizeof(type) + 1) & ~1))))
#endif
#define va_end(ap)
#endif
