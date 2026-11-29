/* Large/huge model features: >64K heap, huge pointers, far structs */
#include <stdio.h>
#include <stdlib.h>
#include <alloc.h>
#include <string.h>
#include <setjmp.h>

struct rec { long id; char name[20]; struct rec far *next; };

static int near helper(int x) { return x * 3; }
int far farfunc(int x) { return helper(x) + 1; }

struct rec makerec(long id, char *nm) { struct rec r; r.id = id; strcpy(r.name, nm); r.next = 0; return r; }

jmp_buf jb;
void bail(void) { longjmp(jb, 7); }

int main(void)
{
    char huge *big;
    long i, sum = 0;
    struct rec far *head = 0, far *p;
    struct rec local;
    int n;
    void far *blocks[8];
    unsigned long before, after;

    before = farcoreleft();
    /* 200000-byte buffer through a huge pointer */
    big = (char huge *)farmalloc(200000L);
    if (!big) { printf("farmalloc failed\n"); return 1; }
    for (i = 0; i < 200000L; i++) big[i] = (char)(i % 251);
    for (i = 0; i < 200000L; i += 997) sum += big[i];
    printf("huge sum=%ld last=%d\n", sum, big[199999L]);
    printf("huge diff=%ld\n", (long)(&big[150000L] - &big[20000L]));

    /* linked list of far records */
    for (n = 0; n < 500; n++) {
        p = (struct rec far *)farmalloc(sizeof(struct rec));
        p->id = n * 1000L;
        sprintf(local.name, "node%d", n);
        _fstrcpy(p->name, local.name);
        p->next = head;
        head = p;
    }
    for (n = 0, p = head; p; p = p->next) n++;
    printf("list n=%d head=%ld %Fs\n", n, head->id, head->name);

    /* struct copy through far pointers */
    local = *head;
    p = head->next->next;
    *head->next = makerec(42L, "copied");
    head->next->next = p;
    printf("struct copy %ld %s | %ld %Fs\n", local.id, local.name, head->next->id, head->next->name);

    /* malloc/free churn */
    for (n = 0; n < 8; n++) blocks[n] = farmalloc(30000L);
    for (n = 0; n < 8; n += 2) farfree(blocks[n]);
    blocks[0] = farmalloc(25000L);
    printf("reuse ok=%d\n", blocks[0] != 0);
    for (n = 1; n < 8; n += 2) farfree(blocks[n]);
    farfree(blocks[0]);
    while (head) { p = head->next; farfree(head); head = p; }
    farfree((void far *)big);
    after = farcoreleft();
    printf("heap restored=%d\n", after >= before);
    if (after < before) printf("before=%lu after=%lu\n", before, after);

    printf("calls %d %d\n", farfunc(5), helper(2));
    if ((n = setjmp(jb)) == 0) bail();
    printf("longjmp=%d\n", n);
    {
        char *s = (char *)malloc(100);
        strcpy(s, "malloc'd string");
        printf("%s %d\n", s, (int)strlen(s));
        free(s);
    }
    return 0;
}
