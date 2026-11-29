/* ctype.h - RetroC (Turbo C compatible) */
#ifndef __CTYPE_H
#define __CTYPE_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#define _IS_SP  1
#define _IS_DIG 2
#define _IS_UPP 4
#define _IS_LOW 8
#define _IS_HEX 16
#define _IS_CTL 32
#define _IS_PUN 64
#define _IS_BLK 128
extern unsigned char _ctype[];
#define isalnum(c) (_ctype[(c) + 1] & (_IS_DIG | _IS_UPP | _IS_LOW))
#define isalpha(c) (_ctype[(c) + 1] & (_IS_UPP | _IS_LOW))
#define isascii(c) ((unsigned)(c) < 128)
#define iscntrl(c) (_ctype[(c) + 1] & _IS_CTL)
#define isdigit(c) (_ctype[(c) + 1] & _IS_DIG)
#define isgraph(c) ((c) >= 0x21 && (c) <= 0x7e)
#define islower(c) (_ctype[(c) + 1] & _IS_LOW)
#define isprint(c) ((c) >= 0x20 && (c) <= 0x7e)
#define ispunct(c) (_ctype[(c) + 1] & _IS_PUN)
#define isspace(c) (_ctype[(c) + 1] & _IS_SP)
#define isupper(c) (_ctype[(c) + 1] & _IS_UPP)
#define isxdigit(c) (_ctype[(c) + 1] & (_IS_DIG | _IS_HEX))
#define _toupper(c) ((c) + 'A' - 'a')
#define _tolower(c) ((c) + 'a' - 'A')
#define toascii(c) ((c) & 0x7f)
int tolower(int ch);
int toupper(int ch);
#ifdef __cplusplus
}
#endif
#endif
