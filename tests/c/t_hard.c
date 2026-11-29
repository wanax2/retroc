#include <stdio.h>
#include <string.h>
#include "t_hard2.h"

typedef struct { int x, y; } PT;
typedef struct { PT pts[3]; char tag[4]; long id; } SHAPE;

SHAPE shapes[2] = { { { { 1, 2 }, { 3, 4 }, { 5, 6 } }, "abc", 100000L }, { { { 7, 8 } }, "x", -1L } };

PT mkpt(int x, int y) { PT p; p.x = x; p.y = y; return p; }
PT addpt(PT a, PT b) { return mkpt(a.x + b.x, a.y + b.y); }

static int twice(int v) { return v * 2; }
int (*pick(int which))(int) { return which ? twice : shared_triple; }

int sum2d(int m[][3], int rows)
{
    int i, j, s = 0;
    for (i = 0; i < rows; i++) for (j = 0; j < 3; j++) s += m[i][j];
    return s;
}

void bump_all(int *p, int n) { while (n--) *p++ += 5; }

#define SWAP(a, b) do { int t_ = (a); (a) = (b); (b) = t_; } while (0)

int main(void)
{
    int m[2][3] = { { 1, 2, 3 }, { 4, 5, 6 } };
    int arr[5] = { 1, 2 }, i, a = 3, b = 9;
    char **pp, *strs[2];
    SHAPE *sp = &shapes[0];
    PT p;
    unsigned char uc = 255;
    char c = 'A';
    long big = 70000L;
    unsigned u = 40000u;

    printf("f().x=%d\n", addpt(mkpt(1, 2), mkpt(10, 20)).y);
    p = addpt(shapes[0].pts[1], shapes[1].pts[0]);
    printf("p=%d,%d\n", p.x, p.y);
    printf("nested %d %s %ld %d %s\n", shapes[0].pts[2].y, shapes[0].tag, shapes[0].id, shapes[1].pts[1].x, shapes[1].tag);
    sp->pts[1].x += 100;
    sp->pts[1].y++;
    ++sp->id;
    printf("member ops %d %d %ld\n", sp->pts[1].x, shapes[0].pts[1].y, sp->id);
    printf("fnptr %d %d\n", pick(1)(7), pick(0)(7));
    printf("sum2d=%d\n", sum2d(m, 2));
    bump_all(arr, 5);
    for (i = 0; i < 5; i++) printf("%d ", arr[i]);
    printf("\n");
    strs[0] = "first"; strs[1] = "second";
    pp = strs;
    printf("pp %s %c %c\n", *++pp, **pp, *(*pp + 2));
    SWAP(a, b);
    printf("swap %d %d\n", a, b);
    uc += 10;
    c += 2;
    printf("narrow %d %c\n", uc, c);
    printf("divmod %d %d %d %d\n", -7 / 2, -7 % 2, 7 / -2, 7 % -2);
    printf("mixed %d %d\n", big > u, (long)u == 40000L);
    printf("ucmp %d\n", u > 30000);
    printf("ext %d %d %s\n", shared_counter, shared_add(4, 5), shared_name);
    shared_counter = 77;
    printf("ext2 %d\n", shared_get());
    printf("sizeof expr %d %d %d\n", (int)sizeof arr, (int)sizeof(arr[0]), (int)sizeof shapes[0].tag);
    switch (c) {
    case 'C': printf("C ");
    case 'D': printf("D(fall) ");
        break;
    case 'E': printf("E ");
    }
    printf("\n");
    {
        register int r1 = 5;
        volatile int v1 = 6;
        const int k1 = 7;
        printf("quals %d\n", r1 + v1 + k1);
    }
    {
        char s[20] = "abc";
        printf("partial %d %d %s\n", s[3], s[19], s);
    }
    {
        int x = 0;
        x = x++ + 1;
        i = 10;
        while (i-- > 0 && (i % 3 != 0 || i == 9)) x++;
        printf("loop x=%d i=%d\n", x, i);
    }
    return 0;
}
