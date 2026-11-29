/* _rtl.h - private helpers for the RetroC runtime library */
#ifndef __RTL_H
#define __RTL_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
/* load a data pointer argument into DS:reg (far data) or reg (near data) */
#if defined(__FARDATA__)
#define LOADDS(reg, p) asm lds reg, p
#define LOADES(reg, p) asm les reg, p
#else
#define LOADDS(reg, p) asm mov reg, p
#define LOADES(reg, p) asm push ds; asm pop es; asm mov reg, p
#endif
#ifdef __cplusplus
}
#endif
#endif
