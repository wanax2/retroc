/* Classic K&R and Turbo C idioms */
#include <stdio.h>
#include <setjmp.h>
#include <stdarg.h>
#include <string.h>

#define SQUARE(x) ((x) * (x))
#define STR(x) #x
#define XSTR(x) STR(x)
#define CAT(a, b) a##b
#define MAXV 100

typedef struct { unsigned ready : 1; unsigned mode : 3; int level : 4; unsigned rest : 8; } FLAGS;
typedef union { long l; int w[2]; unsigned char b[4]; } SPLIT;

struct emp { char *name; int age; double pay; };
struct emp staff[] = { { "Ann", 34, 1200.5 }, { "Bob", 28, 990.0 }, { "Cy", 45, 2000.25 } };
int primes[] = { 2, 3, 5, 7, 11, 13 };
char greeting[] = "hi there";
char *ptrs[] = { greeting, greeting + 3 };
int *pp = &primes[2];

jmp_buf env;

/* K&R definitions */
max(a, b)
int a, b;
{
    return a > b ? a : b;
}

double scale(x, f)
double x; float f;
{
    return x * f;
}

int counter()
{
    static int n = 0;
    return ++n;
}

int total(int count, ...)
{
    va_list ap;
    int s = 0;
    va_start(ap, count);
    while (count--) s += va_arg(ap, int);
    va_end(ap);
    return s;
}

void fmt(char *buf, char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    vsprintf(buf, f, ap);
    va_end(ap);
}

void deep(int n)
{
    if (n == 0) longjmp(env, 42);
    deep(n - 1);
}

int classify(int c)
{
    switch (c) {
    case 0: return 10;
    case 1: return 11;
    case 2: return 12;
    case 3: return 13;
    case 5: return 15;
    case 6: return 16;
    case 7: return 17;
    default: return -1;
    }
}

int main()
{
    FLAGS f;
    SPLIT sp;
    int i, CAT(var, 1) = 7;
    unsigned u = 65535u;
    int x = 32767;
    char c = (char)200;
    unsigned char uc = 200;
    char buf[64];
    int r;

    printf("macro %d %s %s %d\n", SQUARE(3 + 1), STR(a + b), XSTR(MAXV), var1);
    f.ready = 1; f.mode = 5; f.level = -3; f.rest = 0xAB;
    printf("bitfields %d %d %d %X size=%d\n", f.ready, f.mode, f.level, f.rest, (int)sizeof(f));
    f.mode++;
    f.mode += 3;
    printf("bf arith %d\n", f.mode);
    memset(&sp, 0, sizeof sp);
    sp.l = 0x12345678L;
    printf("union %X %X %X\n", sp.w[0], sp.w[1], sp.b[0]);
    printf("staff %s %d %.2f\n", staff[2].name, staff[1].age, staff[0].pay);
    printf("init %d %s %s %d\n", primes[5], ptrs[0], ptrs[1], *pp);
    printf("kr %d %.2f\n", max(3, 9), scale(2.0, 1.5));
    counter(); counter();
    printf("static %d\n", counter());
    printf("varargs %d\n", total(4, 1, 2, 3, 4));
    fmt(buf, "%s-%d-%c", "x", 5, 'q');
    printf("vsprintf %s\n", buf);
    u++;
    x++;
    printf("wrap u=%u x=%d\n", u, x);
    printf("char %d %d\n", c, uc);
    printf("promote %d\n", (unsigned char)250 + (unsigned char)10);
    printf("shifts %d %u %d\n", -16 >> 2, 0xF000u >> 4, 1 << 15);
    printf("twochar %X\n", 'AB');
    printf("escape [%s]\n", "tab\there\x41\101\\");
    for (i = 0; i < 9; i++) printf("%d ", classify(i));
    printf("\n");
    if ((r = setjmp(env)) == 0) {
        deep(5);
        printf("not reached\n");
    } else printf("longjmp %d\n", r);
    i = (1, 2, 3);
    printf("comma %d\n", i);
    {
        struct emp e = staff[1], *ep = &e;
        ep->age += 2;
        printf("struct copy %s %d %d\n", e.name, e.age, staff[1].age);
    }
    printf("sizes %d %d %d %d %d %d\n", (int)sizeof(int), (int)sizeof(long), (int)sizeof(char *), (int)sizeof(char far *), (int)sizeof(double), (int)sizeof(long double));
    printf("turboc %X\n", __TURBOC__);
    return 0;
}
