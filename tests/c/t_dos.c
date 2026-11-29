#include <stdio.h>
#include <dos.h>
#include <string.h>
#include <stdlib.h>

static volatile int ticks;
void interrupt (*oldvec)(void);

void interrupt myhandler(void)
{
    ticks += 10;
}

int addasm(int a, int b)
{
    int r;
    asm mov ax, a
    asm add ax, b
    asm mov r, ax
    return r;
}

int loopasm(int n)
{
    int total;
    asm {
        xor ax, ax
        mov cx, n
        jcxz done
    again:
        add ax, cx
        loop again
    done:
        mov total, ax
    }
    return total;
}

int main(int argc, char *argv[])
{
    union REGS r;
    struct SREGS s;
    unsigned char far *tail;
    char far *fp;
    static char local[16];
    int i;

    /* DOS version through pseudo registers */
    _AH = 0x30;
    geninterrupt(0x21);
    printf("dos major=%d\n", _AL);

    /* int86 / intdos */
    r.h.ah = 0x30;
    intdos(&r, &r);
    printf("intdos al=%d ah=%d\n", r.h.al, r.h.ah);

    /* write a string with DOS function 9 through intdosx */
    strcpy(local, "via int21/9$");
    segread(&s);
    r.h.ah = 9;
    r.x.dx = (unsigned)local;
    intdosx(&r, &r, &s);
    printf("\n");

    /* far pointer into the PSP command tail */
    tail = (unsigned char far *)MK_FP(_psp, 0x80);
    printf("tail len=%d first=%c\n", tail[0], tail[2]);
    printf("argc=%d argv1=%s argv2=%s\n", argc, argv[1], argv[2]);

    /* far pointer to near data */
    fp = (char far *)local;
    fp[0] = 'V';
    printf("far write=%c seg ok=%d\n", local[0], FP_SEG(fp) == _DS);
    printf("peekb=%c\n", peekb(_DS, (unsigned)local));
    pokeb(_DS, (unsigned)local + 1, 'Z');
    printf("pokeb=%c\n", local[1]);

    /* interrupt function installed with setvect, invoked with geninterrupt */
    oldvec = getvect(0x60);
    setvect(0x60, myhandler);
    for (i = 0; i < 3; i++) geninterrupt(0x60);
    setvect(0x60, oldvec);
    printf("ticks=%d\n", ticks);

    /* inline assembly */
    printf("asm add=%d loop=%d\n", addasm(1200, 34), loopasm(10));

    /* __emit__: inc ax */
    _AX = 41;
    __emit__(0x40);
    printf("emit=%d\n", _AX);

    printf("env RETRO=%s\n", getenv("RETRO"));
    return 3;
}
