#include <stdio.h>
#include "t_pp.h"
#include "t_pp.h"

#define EMPTY
#define F(x, y) x + y
#define G(x) F(x, 1) * 2
#define PASTE(a, b, c) a ## b ## c
#define SHOW(e) printf(#e " = %d\n", e)
#define VER __TURBOC__
#if VER >= 0x0200 && defined(__MSDOS__)
#define MODE "tc2+"
#elif VER >= 0x0100
#define MODE "tc1"
#else
#define MODE "other"
#endif
#ifndef GUARD_VALUE
#error guard missing
#endif
#ifdef __cplusplus
#error not c++
#endif
#if 0
this is skipped 'unterminated and "odd text
#endif

int PASTE(fo, o, bar) = 99;

int main(void)
{
    SHOW(G(3));
    SHOW(foobar);
    SHOW(GUARD_VALUE EMPTY);
    printf("mode %s msdos=%d\n", MODE, __MSDOS__);
    printf("line %d\n", __LINE__);
#undef F
#define F(x, y) x * y
    SHOW(F(2 + 3, 4));
    printf("%s\n", "multi" "part" " string");
    return 0;
}
