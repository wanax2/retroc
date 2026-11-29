/* mixed.c - C calling assembler. Build: rcc -v mixed.c sumasm.asm
   then debug it in rcide: F7 steps into sum_array's source. */
#include <stdio.h>

int sum_array(int *a, int n);

int main(void)
{
    int v[5] = { 1, 2, 3, 4, 5 };
    int total = sum_array(v, 5);
    printf("sum = %d\n", total);
    return 0;
}
