#include <stdio.h>
#include <stdlib.h>

long fact(int n) { return n <= 1 ? 1L : n * fact(n - 1); }

int main(void)
{
    long a = 123456789L, b = -98765L, c;
    unsigned long u = 4000000000UL;
    int i;
    printf("%ld %ld\n", a, b);
    printf("add=%ld sub=%ld\n", a + b, a - b);
    printf("mul=%ld\n", a * 7L);
    printf("div=%ld mod=%ld\n", a / b, a % b);
    printf("udiv=%lu umod=%lu\n", u / 7UL, u % 7UL);
    printf("shift=%ld %ld %lu\n", a << 3, b >> 2, u >> 5);
    printf("fact12=%ld\n", fact(12));
    c = 0;
    for (i = 0; i < 100; i++) c += (long)i * i;
    printf("sumsq=%ld\n", c);
    printf("cmp=%d %d %d %d\n", a > b, a < b, u > 3000000000UL, -1L < 0L);
    printf("hex=%lx %lX\n", 0xDEADBEEFL, 0x12345678L);
    printf("labs=%ld atol=%ld\n", labs(-5000000L), atol("-1234567"));
    printf("strtoul=%lu\n", strtoul("0xFFFFFFFF", NULL, 16));
    c = 1000000L;
    c *= 3; c /= 7; c -= 5; c += 17; c %= 1000;
    printf("compound=%ld\n", c);
    {
        long x = 65536L * 3 + 5;
        int lo = (int)x;
        printf("trunc=%d\n", lo);
    }
    return 0;
}
