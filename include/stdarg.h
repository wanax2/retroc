#ifndef __STDARG_H
#define __STDARG_H
#include <_defs.h>
typedef void *va_list;
#if defined(__WIN64__)
/* Windows x64: every argument occupies one 8-byte slot; aggregates that are not
   1, 2, 4 or 8 bytes long are passed by reference */
#define __vbyref(t) (sizeof(t) > 8 || (sizeof(t) & (sizeof(t) - 1)))
#define va_start(ap, parmN) ((void)((ap) = (va_list)((char *)(&parmN) + 8)))
#define va_arg(ap, type) (*(__vbyref(type) ? *(type **)((*(char **)&(ap) += 8) - 8) : (type *)((*(char **)&(ap) += 8) - 8)))
#else
#define __size(x) ((sizeof(x) + sizeof(int) - 1) & ~(sizeof(int) - 1))
#define va_start(ap, parmN) ((void)((ap) = (va_list)((char *)(&parmN) + __size(parmN))))
#define va_arg(ap, type) (*(type *)(((*(char **)&(ap)) += __size(type)) - (__size(type))))
#endif
#define va_end(ap) ((void)0)
#endif
