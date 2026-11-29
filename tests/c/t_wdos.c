/* dos.h / dir.h / io.h services on the Windows target */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dos.h>
#include <dir.h>
#include <io.h>
#include <fcntl.h>
#include <time.h>
#include <conio.h>
#include <sys/stat.h>
#include <bios.h>

int main(int argc, char **argv)
{
    struct date d;
    struct time t;
    struct ffblk f;
    union REGS r;
    char cwd[260], cwd2[260];
    int n, h, done;
    long tm;

    getdate(&d);
    gettime(&t);
    printf("date sane %d\n", d.da_year >= 2020 && d.da_mon >= 1 && d.da_mon <= 12 && d.da_day >= 1 && t.ti_hour < 24);
    tm = dostounix(&d, &t);
    printf("dostounix close %d\n", labs(tm - (long)time(NULL)) < 5);
    unixtodos(86400L * 365 + 3600 * 5 + 61, &d, &t);
    printf("unixtodos %d-%d-%d %d:%d:%d\n", d.da_year, d.da_mon, d.da_day, t.ti_hour, t.ti_min, t.ti_sec);

    r.h.ah = 0x30;
    intdos(&r, &r);
    printf("dos version %d\n", r.h.al);
    r.h.ah = 0x2A;
    intdos(&r, &r);
    printf("int21/2A year ok %d\n", r.x.cx >= 2020);

    getcwd(cwd, sizeof cwd);
    mkdir("RCTEST.DIR");
    printf("chdir %d\n", chdir("RCTEST.DIR"));
    getcwd(cwd2, sizeof cwd2);
    printf("cwd longer %d\n", strlen(cwd2) > strlen(cwd));
    for (n = 0; n < 3; n++) {
        char name[20];
        sprintf(name, "FILE%d.TXT", n);
        h = open(name, O_CREAT | O_WRONLY | O_TEXT, S_IWRITE);
        write(h, "abc\n", 4 + n * 0);
        close(h);
    }
    h = open("NOTES.DOC", O_CREAT | O_RDWR | O_BINARY, S_IWRITE);
    write(h, "0123456789", 10);
    lseek(h, 2L, SEEK_SET);
    {
        char b[4];
        read(h, b, 3);
        b[3] = 0;
        printf("lseek/read %s len %ld\n", b, filelength(h));
    }
    close(h);
    n = 0;
    done = findfirst("*.TXT", &f, 0);
    while (!done) { n++; printf("found %s %ld\n", f.ff_name, f.ff_fsize); done = findnext(&f); }
    printf("txt files %d\n", n);
    n = 0;
    done = findfirst("*.*", &f, FA_DIREC);
    while (!done) { if (f.ff_attrib & FA_DIREC) n++; done = findnext(&f); }
    printf("dirs (. and ..) %d\n", n);
    printf("access %d %d\n", access("NOTES.DOC", 0), access("NONE.XYZ", 0));
    n = rename("NOTES.DOC", "N2.DOC");
    printf("rename %d", n);
    printf(" unlink %d\n", unlink("N2.DOC"));
    for (n = 0; n < 3; n++) { char name[20]; sprintf(name, "FILE%d.TXT", n); unlink(name); }
    chdir("..");
    printf("rmdir %d\n", rmdir("RCTEST.DIR"));
    printf("findfirst missing %d\n", findfirst("NOPE*.QQQ", &f, 0));
    printf("argc %d %s\n", argc, argc > 1 ? argv[1] : "-");
    printf("env path set %d\n", getenv("PATH") != NULL);
    {
        long t0 = biostime(0, 0L);
        delay(300);
        printf("biostime advanced %d\n", biostime(0, 0L) - t0 >= 4);
    }
    return 0;
}
