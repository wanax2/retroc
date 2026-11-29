#ifndef __SETJMP_H
#define __SETJMP_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(__WIN64__)
typedef unsigned long long jmp_buf[10];
#else
typedef struct __jmp_buf { unsigned j_sp, j_bp, j_si, j_di, j_ip, j_ss, j_flag, j_cs, j_es, j_ds; } jmp_buf[1];
#endif
int setjmp(jmp_buf jmpb);
void longjmp(jmp_buf jmpb, int retval);
#ifdef __cplusplus
}
#endif
#endif
