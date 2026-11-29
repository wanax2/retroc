#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ---- sieve */
#define SIZE 8190
char flags[SIZE + 1];
int sieve(void)
{
    int i, prime, k, count = 0;
    for (i = 0; i <= SIZE; i++) flags[i] = 1;
    for (i = 0; i <= SIZE; i++) {
        if (flags[i]) {
            prime = i + i + 3;
            for (k = i + prime; k <= SIZE; k += prime) flags[k] = 0;
            count++;
        }
    }
    return count;
}

/* ---- hanoi */
int moves;
void hanoi(int n, int from, int to, int via)
{
    if (n == 0) return;
    hanoi(n - 1, from, via, to);
    moves++;
    hanoi(n - 1, via, to, from);
}

/* ---- n queens */
int cols[12], solutions;
int safe(int row, int col)
{
    int r;
    for (r = 0; r < row; r++)
        if (cols[r] == col || abs(cols[r] - col) == row - r) return 0;
    return 1;
}
void queens(int row, int n)
{
    int c;
    if (row == n) { solutions++; return; }
    for (c = 0; c < n; c++) if (safe(row, c)) { cols[row] = c; queens(row + 1, n); }
}

/* ---- hash table word count */
struct word { char *text; int count; struct word *next; };
struct word *table[101];
unsigned hash(char *s) { unsigned h = 0; while (*s) h = h * 31 + *s++; return h % 101; }
void addword(char *w)
{
    unsigned h = hash(w);
    struct word *p;
    for (p = table[h]; p; p = p->next) if (strcmp(p->text, w) == 0) { p->count++; return; }
    p = (struct word *)malloc(sizeof *p);
    p->text = strdup(w);
    p->count = 1;
    p->next = table[h];
    table[h] = p;
}

/* ---- expression evaluator */
char *ep;
long expr(void);
long factor(void)
{
    long v = 0;
    while (*ep == ' ') ep++;
    if (*ep == '(') { ep++; v = expr(); ep++; return v; }
    if (*ep == '-') { ep++; return -factor(); }
    while (isdigit(*ep)) v = v * 10 + (*ep++ - '0');
    return v;
}
long term(void)
{
    long v = factor();
    for (;;) {
        while (*ep == ' ') ep++;
        if (*ep == '*') { ep++; v *= factor(); }
        else if (*ep == '/') { ep++; v /= factor(); }
        else if (*ep == '%') { ep++; v %= factor(); }
        else return v;
    }
}
long expr(void)
{
    long v = term();
    for (;;) {
        while (*ep == ' ') ep++;
        if (*ep == '+') { ep++; v += term(); }
        else if (*ep == '-') { ep++; v -= term(); }
        else return v;
    }
}
long eval(char *s) { ep = s; return expr(); }

/* ---- matrix */
void matmul(double a[4][4], double b[4][4], double c[4][4])
{
    int i, j, k;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            c[i][j] = 0;
            for (k = 0; k < 4; k++) c[i][j] += a[i][k] * b[k][j];
        }
}

/* ---- mandelbrot */
void mandel(void)
{
    int x, y, it;
    for (y = -6; y <= 6; y++) {
        for (x = -20; x <= 8; x++) {
            double cr = x / 10.0, ci = y / 6.0, zr = 0, zi = 0, t;
            for (it = 0; it < 30 && zr * zr + zi * zi < 4.0; it++) {
                t = zr * zr - zi * zi + cr;
                zi = 2 * zr * zi + ci;
                zr = t;
            }
            putchar(" .:-=+*#%@"[it % 10]);
        }
        putchar('\n');
    }
}

int cmpstr(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }

int main(void)
{
    static char text[] = "the quick brown fox jumps over the lazy dog the fox the end";
    char *w, *names[] = { "zeta", "alpha", "mu", "beta", "omega", "gamma" };
    double a[4][4], b[4][4], c[4][4];
    int i, j, total = 0;
    struct word *p;

    printf("primes=%d\n", sieve());
    hanoi(12, 1, 3, 2);
    printf("hanoi moves=%d\n", moves);
    queens(0, 8);
    printf("queens(8)=%d\n", solutions);
    for (w = strtok(text, " "); w; w = strtok(NULL, " ")) addword(w);
    for (i = 0; i < 101; i++) for (p = table[i]; p; p = p->next) if (p->count > 1) printf("%s:%d ", p->text, p->count);
    printf("\n");
    printf("eval=%ld %ld %ld\n", eval("1 + 2 * 3"), eval("(100000 - 1) * 7 % 1000"), eval("-(4 + 6) / 3"));
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) { a[i][j] = i + j; b[i][j] = i == j ? 2.0 : 0.5; }
    matmul(a, b, c);
    for (i = 0; i < 4; i++) printf("%.1f %.1f %.1f %.1f\n", c[i][0], c[i][1], c[i][2], c[i][3]);
    qsort(names, 6, sizeof(char *), cmpstr);
    for (i = 0; i < 6; i++) printf("%s ", names[i]);
    printf("\n");
    for (i = 0; i < 1000; i++) total = (total * 7 + i) % 9973;
    printf("lcg=%d\n", total);
    mandel();
    return 0;
}
