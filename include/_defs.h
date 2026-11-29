/* _defs.h - common RetroC library definitions */
#ifndef __DEFS_H
#define __DEFS_H
#ifdef __cplusplus
extern "C" {
#endif
#ifndef _Cdecl
#define _Cdecl cdecl
#endif
#ifndef _CType
#define _CType cdecl
#endif
#ifndef _Pascal
#define _Pascal pascal
#endif
#ifndef _FAR
#define _FAR far
#endif
#define _FARFUNC
#define _FARCALL
#define _FARDATA
#define _CLASSTYPE
#define _EXPFUNC
#define _EXPDATA
#define _EXPCLASS
#define _RTLENTRY cdecl
#define _RTLENTRYF cdecl
#define _USERENTRY cdecl
#define _EXP_FUNC
#ifndef NULL
#if defined(__WIN64__)
#define NULL 0LL
#elif defined(__TINY__) || defined(__SMALL__) || defined(__MEDIUM__)
#define NULL 0
#else
#define NULL 0L
#endif
#endif
#ifdef __cplusplus
}
#endif
#endif
