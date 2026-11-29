/* ctype.c - character classification table */
#include <ctype.h>
#define S _IS_SP
#define D _IS_DIG
#define U _IS_UPP
#define L _IS_LOW
#define H _IS_HEX
#define C _IS_CTL
#define P _IS_PUN
#define B _IS_BLK
unsigned char _ctype[257] = {
    0,
    C, C, C, C, C, C, C, C, C, C|S, C|S, C|S, C|S, C|S, C, C,
    C, C, C, C, C, C, C, C, C, C, C, C, C, C, C, C,
    S|B, P, P, P, P, P, P, P, P, P, P, P, P, P, P, P,
    D, D, D, D, D, D, D, D, D, D, P, P, P, P, P, P,
    P, U|H, U|H, U|H, U|H, U|H, U|H, U, U, U, U, U, U, U, U, U,
    U, U, U, U, U, U, U, U, U, U, U, P, P, P, P, P,
    P, L|H, L|H, L|H, L|H, L|H, L|H, L, L, L, L, L, L, L, L, L,
    L, L, L, L, L, L, L, L, L, L, L, P, P, P, P, C
};
int tolower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
