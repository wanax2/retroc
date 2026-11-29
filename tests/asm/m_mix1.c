/* C and assembler modules together: calls in both directions, shared variables */
#include <stdio.h>

int asmadd(int a, int b);
long asmmul(int a, int b);
int asmcallback(int x);
void asmfill(char far *p, int n, int c);
extern int asmvar;
extern char asmmsg[];
int cglobal = 40;

int ctwice(int v) { return v * 2 + cglobal; }

int main(void)
{
    char buf[8];
    printf("asmadd %d\n", asmadd(30, 12));
    printf("asmmul %ld\n", asmmul(300, 500));
    printf("asmvar %d\n", asmvar);
    asmvar = 77;
    printf("callback %d\n", asmcallback(5));
    printf("asmmsg %s\n", asmmsg);
    asmfill(buf, 5, 'z');
    buf[5] = 0;
    printf("fill %s\n", buf);
    return 0;
}
