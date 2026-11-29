#ifndef __STDDEF_H
#define __STDDEF_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef _PTRDIFF_T
#define _PTRDIFF_T
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#endif
#ifndef _SIZE_T
#define _SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
#ifndef _WCHAR_T
#define _WCHAR_T
typedef char wchar_t;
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
#define offsetof(s, m) ((size_t)&(((s *)0)->m))
extern int errno;
#ifdef __cplusplus
}
#endif
#endif
