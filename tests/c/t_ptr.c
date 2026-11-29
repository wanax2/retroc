#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct node { int val; struct node *next; };

struct node *push(struct node *head, int v)
{
    struct node *n = (struct node *)malloc(sizeof(struct node));
    n->val = v;
    n->next = head;
    return n;
}

int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int apply(int (*fn)(int), int x) { return fn(x); }
int twice(int x) { return x * 2; }
int square(int x) { return x * x; }

int main(void)
{
    struct node *list = NULL, *p;
    int arr[8] = { 5, 3, 9, 1, 7, 2, 8, 4 };
    int (*ops[2])(int);
    char *words[] = { "pear", "apple", "fig" };
    char **w;
    int i, *ip;
    char *dup;
    for (i = 1; i <= 5; i++) list = push(list, i * 10);
    for (p = list; p; p = p->next) printf("%d ", p->val);
    printf("\n");
    qsort(arr, 8, sizeof(int), cmp);
    for (i = 0; i < 8; i++) printf("%d", arr[i]);
    printf("\n");
    ops[0] = twice; ops[1] = square;
    printf("fp %d %d %d\n", apply(twice, 21), ops[1](9), (*ops[0])(5));
    for (w = words; w < words + 3; w++) printf("%s,", *w);
    printf("\n");
    ip = &arr[2];
    printf("ptr arith %d %d %d\n", *ip, ip[1], *(ip + 3));
    printf("diff %d\n", (int)(&arr[7] - ip));
    dup = strdup("Turbo");
    strcat(dup, "");
    printf("dup=%s cmp=%d chr=%s rchr=%s str=%s\n", dup, strcmp("abc", "abd") < 0, strchr("hello", 'l'), strrchr("hello", 'l'), strstr("borland", "land"));
    {
        char buf[20];
        memset(buf, 'x', 5);
        buf[5] = 0;
        memcpy(buf + 1, "AB", 2);
        printf("mem=%s\n", buf);
        memmove(buf + 1, buf, 4);
        printf("move=%s\n", buf);
    }
    {
        int *big = (int *)calloc(100, sizeof(int));
        int s = 0;
        for (i = 0; i < 100; i++) big[i] = i;
        big = (int *)realloc(big, 200 * sizeof(int));
        for (i = 100; i < 200; i++) big[i] = i;
        for (i = 0; i < 200; i++) s += big[i] & 7;
        printf("heap sum=%d\n", s);
        free(big);
    }
    {
        char s[] = "a,b;;c d";
        char *t = strtok(s, ",; ");
        while (t) { printf("[%s]", t); t = strtok(NULL, ",; "); }
        printf("\n");
    }
    printf("upr=%s\n", strupr(strcpy((char *)malloc(10), "mixed")));
    return 0;
}
