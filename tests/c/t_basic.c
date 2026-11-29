#include <stdio.h>
#include <string.h>

int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int counter;
int bump(void) { return ++counter; }

struct point { int x, y; };
struct rect { struct point a, b; char name[8]; };

int area(struct rect r) { return (r.b.x - r.a.x) * (r.b.y - r.a.y); }
struct point mid(struct rect *r) { struct point p; p.x = (r->a.x + r->b.x) / 2; p.y = (r->a.y + r->b.y) / 2; return p; }

int sum(int *a, int n) { int s = 0, i; for (i = 0; i < n; i++) s += a[i]; return s; }

enum color { RED, GREEN = 5, BLUE };

int main(void)
{
    int i, j, a[10];
    char buf[50];
    struct rect r;
    struct point m;
    char *s = "hello";
    int matrix[3][4];
    printf("fib(15)=%d\n", fib(15));
    for (i = 0; i < 10; i++) a[i] = i * i;
    printf("sum=%d\n", sum(a, 10));
    r.a.x = 1; r.a.y = 2; r.b.x = 11; r.b.y = 22;
    strcpy(r.name, "box");
    printf("area=%d name=%s\n", area(r), r.name);
    m = mid(&r);
    printf("mid=%d,%d\n", m.x, m.y);
    printf("enum %d %d %d\n", RED, GREEN, BLUE);
    for (i = 0; i < 3; i++) for (j = 0; j < 4; j++) matrix[i][j] = i * 10 + j;
    printf("matrix[2][3]=%d\n", matrix[2][3]);
    i = 0;
    while (s[i]) i++;
    printf("len=%d strlen=%d\n", i, (int)strlen(s));
    sprintf(buf, "%5d|%-5d|%05d|%x|%X|%o|%c|%s", 42, 42, 42, 255, 255, 8, 'A', "str");
    printf("%s\n", buf);
    j = 0;
    do { j += 3; } while (j < 20);
    printf("do=%d\n", j);
    switch (j) { case 21: printf("case21\n"); break; default: printf("default\n"); }
    for (i = 0; i < 10; i++) { if (i == 3) continue; if (i == 6) break; printf("%d ", i); }
    printf("\n");
    printf("bump %d %d %d\n", bump(), bump(), bump());
    i = 5; j = i++ + ++i;
    printf("inc i=%d j=%d\n", i, j);
    i = 7; i <<= 2; i |= 1; i ^= 0x10; i %= 7;
    printf("ops=%d\n", i);
    printf("ternary=%s\n", i > 2 ? "big" : "small");
    printf("logic=%d %d %d\n", 1 && 0, 1 || 0, !5);
    printf("neg=%d bitnot=%d\n", -i, ~i);
    printf("cmp=%d%d%d%d%d%d\n", 3 < 4, 3 > 4, 3 <= 3, 3 >= 4, 3 == 3, 3 != 3);
    printf("sizeof=%d %d\n", (int)sizeof(struct point), (int)sizeof(r));
    goto skip;
    printf("not printed\n");
skip:
    printf("done\n");
    return 0;
}
