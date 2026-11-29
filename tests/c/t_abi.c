/* Calling convention / 64-bit features (Windows x64 target); output comparable with gcc */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

struct s1 { char a; };
struct s2 { short a; };
struct s3 { char a, b, c; };
struct s4 { int a; };
struct s8 { int a, b; };
struct s12 { int a, b, c; };
struct s40 { double d[5]; };
struct mix { char c; double d; short s; };

struct s3 mk3(int x) { struct s3 r; r.a = x; r.b = x + 1; r.c = x + 2; return r; }
struct s8 mk8(int x) { struct s8 r; r.a = x; r.b = -x; return r; }
struct s12 mk12(int x) { struct s12 r; r.a = x; r.b = x * 2; r.c = x * 3; return r; }
struct s40 mk40(double x) { struct s40 r; int i; for (i = 0; i < 5; i++) r.d[i] = x * i; return r; }

int take(struct s1 a, struct s2 b, struct s3 c, struct s4 d, struct s8 e, struct s12 f, struct s40 g, struct mix h)
{
    f.a = 999; g.d[0] = 1e9;        /* callee copies must not affect the caller */
    return a.a + b.a + c.a + c.b + c.c + d.a + e.a + e.b + f.b + f.c + (int)g.d[4] + h.c + (int)h.d + h.s;
}

double mixed(int a, double b, float c, int d, double e, float f, char g, double h)
{
    return a + b + c + d + e + f + g + h;
}

int many(int a, int b, int c, int d, int e, int f, int g, int h, int i, int j)
{
    return a - b + c - d + e - f + g - h + i - j * 2;
}

float fsum(float a, float b) { return a + b; }

int vsum(int n, ...)
{
    va_list ap;
    int t = 0, i;
    va_start(ap, n);
    for (i = 0; i < n; i++) t += va_arg(ap, int);
    va_end(ap);
    return t;
}

double vmix(const char *fmt, ...)
{
    va_list ap;
    double t = 0;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt == 'i') t += va_arg(ap, int);
        else if (*fmt == 'd') t += va_arg(ap, double);
        else if (*fmt == 's') { struct s12 s = va_arg(ap, struct s12); t += s.a + s.b + s.c; }
        else if (*fmt == 'p') t += strlen(va_arg(ap, char *));
        else if (*fmt == 'L') t += (double)va_arg(ap, long long);
    }
    va_end(ap);
    return t;
}

static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int (*pick(int k))(int, int, int, int, int, int, int, int, int, int) { return k ? many : 0; }

long long fact(int n) { return n <= 1 ? 1 : n * fact(n - 1); }

int main(void)
{
    struct s1 a = {1};
    struct s2 b = {2};
    struct s3 c = mk3(3);
    struct s4 d = {4};
    struct s8 e = mk8(5);
    struct s12 f = mk12(6);
    struct s40 g = mk40(1.5);
    struct mix h = {7, 8.5, 9};
    long long big = 1;
    unsigned long long u = 0xFFFFFFFFFFFFFFFFULL;
    int arr[] = {5, 3, 9, 1, 7, 2, 8};
    char buf[64];
    int i;

    printf("s3 %d %d %d s8 %d %d s12 %d %d %d s40 %g\n", c.a, c.b, c.c, e.a, e.b, f.a, f.b, f.c, g.d[4]);
    printf("take %d f.a=%d g.d0=%g\n", take(a, b, c, d, e, f, g, h), f.a, g.d[0]);
    printf("mixed %.3f\n", mixed(1, 2.5, 3.25f, 4, 5.125, 6.5f, 7, 8.0625));
    printf("many %d\n", many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
    printf("ptr many %d\n", pick(1)(10, 9, 8, 7, 6, 5, 4, 3, 2, 1));
    printf("fsum %.2f\n", fsum(1.25f, 2.5f));
    printf("vsum %d %d\n", vsum(3, 10, 20, 30), vsum(7, 1, 2, 3, 4, 5, 6, 7));
    printf("vmix %.2f\n", vmix("idsipL", 1, 2.5, f, 4, "hello", 1000000000000LL));
    for (i = 0; i < 40; i++) big *= 3;
    printf("ll %lld %llu %llx\n", big, u, u >> 4);
    printf("ll ops %lld %lld %lld %d\n", big / 7, big % 1000, -big >> 3, big > 1000000000000LL);
    printf("fact20 %lld\n", fact(20));
    printf("ll conv %lld %.1f %llu\n", (long long)-3.75e12, (double)big, (unsigned long long)1.8e19);
    qsort(arr, 7, sizeof(int), cmp);
    for (i = 0; i < 7; i++) printf("%d ", arr[i]);
    printf("\n");
    sprintf(buf, "%5.2f|%-6d|%06x|%s", 3.14159, 42, 255, "ok");
    printf("%s\n", buf);
    printf("sizeof ptr %d ll %d\n", (int)sizeof(void *), (int)sizeof(long long));
    {
        char *p = (char *)malloc(1L << 20);
        memset(p, 'x', 1L << 20);
        p[(1L << 20) - 1] = 0;
        printf("big malloc %ld\n", (long)strlen(p));
        free(p);
    }
    return 0;
}
