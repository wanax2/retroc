/* t_dosx.c - DOS library regressions: interrupt vectors, int86 through a copied
   vector, pseudo-register arithmetic, far data in DOS calls, file name parsing,
   spawn/system, file times and attributes */
#include <stdio.h>
#include <string.h>
#include <dos.h>
#include <dir.h>
#include <io.h>
#include <fcntl.h>
#include <process.h>
#include <stdlib.h>
#include <signal.h>

static int hits;
void interrupt myisr(void) { hits++; }

static int pseudo(void)
{
    _DL = 10;
    _DL--;
    ++_DL;
    _DL += 5;
    return _DL;
}

static int sigs;
static void onsig(int s) { sigs += s; }

int main(void)
{
    union REGS r;
    void interrupt (*old)();
    char path[80], drive[MAXDRIVE], dir[MAXDIR], name[MAXFILE], ext[MAXEXT];
    char local[20];
    struct ftime ft;
    int h, flags;

    /* getvect returns the vector (it is not an interrupt function itself) */
    old = getvect(0x60);
    setvect(0x60, myisr);
    geninterrupt(0x60);
    geninterrupt(0x60);
    printf("isr hits %d, vector restored %d\n", hits, (setvect(0x60, old), getvect(0x60) == old));

    /* int86 through a copy of the DOS vector */
    setvect(0x69, getvect(0x21));
    r.x.ax = 0x3000;
    int86(0x69, &r, &r);
    printf("dos version via int 69h: %s\n", r.h.al >= 2 ? "ok" : "bad");

    printf("pseudo-register arithmetic: %d\n", pseudo());

    /* DOS calls with buffers on the stack (SS != DS in the large data models) */
    strcpy(local, "SUBDIR");
    mkdir(local);
    printf("chdir to stack buffer: %d\n", chdir(local));
    printf("chdir back: %d\n", chdir(".."));
    rmdir(local);

    flags = fnsplit("C:\\TC\\SOURCE\\HELLO.C", drive, dir, name, ext);
    printf("fnsplit %02x [%s] [%s] [%s] [%s]\n", flags, drive, dir, name, ext);
    fnmerge(path, "D:", "\\WORK", "TEST", ".EXE");
    printf("fnmerge %s\n", path);
    flags = fnsplit("*.C", drive, dir, name, ext);
    printf("fnsplit wildcards %02x\n", flags);

    /* file time and attributes */
    h = creat("dosx.tmp", 0x180);
    write(h, "abc", 3);
    ft.ft_year = 1992 - 1980; ft.ft_month = 6; ft.ft_day = 10;
    ft.ft_hour = 12; ft.ft_min = 34; ft.ft_tsec = 28;
    setftime(h, &ft);
    close(h);
    h = open("dosx.tmp", O_RDONLY);
    memset(&ft, 0, sizeof ft);
    getftime(h, &ft);
    close(h);
    printf("ftime %d-%d-%d %d:%02d:%02d\n", ft.ft_year + 1980, ft.ft_month, ft.ft_day, ft.ft_hour, ft.ft_min, ft.ft_tsec * 2);
    printf("attributes %02x\n", _chmod("dosx.tmp", 0) & 0x21);
    unlink("dosx.tmp");

    printf("searchpath finds nothing: %d\n", searchpath("NO_SUCH.EXE") == NULL);
    printf("spawn missing program: %d\n", spawnl(P_WAIT, "NO_SUCH.EXE", "NO_SUCH.EXE", NULL));

    signal(SIGFPE, onsig);
    raise(SIGFPE);
    printf("signal %d\n", sigs);
    return 0;
}
