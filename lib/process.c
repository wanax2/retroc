/* process.c - spawn/exec family, system(), searchpath() */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <process.h>
#include <errno.h>
#include <io.h>
#include <dir.h>
#include <stdarg.h>
#include <alloc.h>
#include <dos.h>

extern char **environ;
extern int _doserrno;
void _cleanup(void);

/* does the name contain a directory part? */
static int _hasdir(const char *p)
{
    for (; *p; p++) if (*p == '\\' || *p == '/' || *p == ':') return 1;
    return 0;
}

static int _hasext(const char *p)
{
    const char *dot = 0;
    for (; *p; p++) {
        if (*p == '.') dot = p;
        else if (*p == '\\' || *p == '/' || *p == ':') dot = 0;
    }
    return dot != 0;
}

static int _isbat(const char *p)
{
    size_t n = strlen(p);
    return n > 4 && stricmp(p + n - 4, ".bat") == 0;
}

/* try name, name.COM, name.EXE (and name.BAT) in one directory */
static char *_tryexts(char *buf, int len, const char *dir, const char *name, int allowBat)
{
    static const char *exts[] = { ".com", ".exe", ".bat", 0 };
    int i;
    if (dir && *dir) {
        strcpy(buf, dir);
        len = strlen(buf);
        if (buf[len - 1] != '\\' && buf[len - 1] != '/' && buf[len - 1] != ':') strcat(buf, "\\");
    } else buf[0] = 0;
    strcat(buf, name);
    if (_hasext(name)) return access(buf, 0) == 0 ? buf : 0;
    len = strlen(buf);
    for (i = 0; exts[i]; i++) {
        if (!allowBat && i == 2) break;
        strcpy(buf + len, exts[i]);
        if (access(buf, 0) == 0) return buf;
    }
    buf[len] = 0;
    return 0;
}

/* locate a program; with usePath, also along PATH */
static char *_findprog(char *buf, const char *name, int usePath)
{
    const char *path, *p;
    char dir[128];
    if (_tryexts(buf, 0, 0, name, 1)) return buf;
    if (!usePath || _hasdir(name)) return 0;
    path = getenv("PATH");
    if (!path) return 0;
    while (*path) {
        int n = 0;
        p = path;
        while (*p && *p != ';') { if (n < 120) dir[n++] = *p; p++; }
        dir[n] = 0;
        if (n && _tryexts(buf, 0, dir, name, 1)) return buf;
        path = *p ? p + 1 : p;
    }
    return 0;
}

char *searchpath(const char *file)
{
    static char buf[160];
    const char *path, *p;
    char dir[128];
    if (access(file, 0) == 0) {
        if (_hasdir(file)) { strcpy(buf, file); return buf; }
        if (!getcwd(buf, 128)) return 0;
        if (buf[strlen(buf) - 1] != '\\' && buf[strlen(buf) - 1] != '/') strcat(buf, "\\");
        strcat(buf, file);
        return buf;
    }
    if (_hasdir(file)) return 0;
    path = getenv("PATH");
    if (!path) return 0;
    while (*path) {
        int n = 0;
        p = path;
        while (*p && *p != ';') { if (n < 120) dir[n++] = *p; p++; }
        dir[n] = 0;
        if (n) {
            strcpy(buf, dir);
            if (buf[n - 1] != '\\' && buf[n - 1] != '/') strcat(buf, "\\");
            strcat(buf, file);
            if (access(buf, 0) == 0) return buf;
        }
        path = *p ? p + 1 : p;
    }
    return 0;
}

#if defined(__WIN64__)
#include <_win64.h>
BOOL CreateProcessA(const char *app, char *cmd, void *pa, void *ta, BOOL inherit, DWORD flags, void *env,
                    const char *dir, void *si, void *pi);
BOOL GetExitCodeProcess(HANDLE h, DWORD *code);

static int _runprog(const char *path, char *const argv[], char *const envp[])
{
    unsigned char si[104], pi[24];
    char *cmd, *envblk = 0;
    size_t len = 0;
    int i;
    DWORD code = 0;
    HANDLE hp, ht;
    for (i = 0; argv && argv[i]; i++) len += strlen(argv[i]) + 3;
    cmd = (char *)malloc(len + strlen(path) + 4);
    if (!cmd) { errno = ENOMEM; return -1; }
    cmd[0] = 0;
    for (i = 0; argv && argv[i]; i++) {
        int q = strchr(argv[i], ' ') != 0 || !argv[i][0];
        if (i) strcat(cmd, " ");
        if (q) strcat(cmd, "\"");
        strcat(cmd, argv[i]);
        if (q) strcat(cmd, "\"");
    }
    if (envp) {
        size_t el = 1;
        char *p;
        for (i = 0; envp[i]; i++) el += strlen(envp[i]) + 1;
        envblk = (char *)malloc(el);
        if (envblk) {
            p = envblk;
            for (i = 0; envp[i]; i++) { strcpy(p, envp[i]); p += strlen(p) + 1; }
            *p = 0;
        }
    }
    memset(si, 0, sizeof si);
    memset(pi, 0, sizeof pi);
    *(DWORD *)si = 104;
    fflush(stdout);
    fflush(stderr);
    if (!CreateProcessA(path, cmd, 0, 0, 1, 0, envblk, 0, si, pi)) {
        free(cmd);
        if (envblk) free(envblk);
        errno = ENOENT;
        return -1;
    }
    memcpy(&hp, pi, sizeof hp);
    memcpy(&ht, pi + 8, sizeof ht);
    WaitForSingleObject(hp, 0xFFFFFFFFUL);
    GetExitCodeProcess(hp, &code);
    CloseHandle(hp);
    CloseHandle(ht);
    free(cmd);
    if (envblk) free(envblk);
    return (int)code;
}

#else

/* EXEC (INT 21h/4B00h): DOS 3+ preserves SS:SP; everything else is saved here */
static int _dosexec(const char *path, void far *pblock)
{
    char far *fp = (char far *)path;
    unsigned ps = FP_SEG(fp), po = FP_OFF(fp), bs = FP_SEG(pblock), bo = FP_OFF(pblock);
    unsigned rax, rcf;
    asm push si
    asm push di
    asm push ds
    asm push bp
    asm mov dx, po
    asm mov bx, bo
    asm mov ax, bs
    asm mov es, ax
    asm mov ax, ps
    asm mov ds, ax
    asm mov ax, 4B00h
    asm int 21h
    asm sbb cx, cx
    asm pop bp
    asm pop ds
    asm pop di
    asm pop si
    asm mov rax, ax
    asm mov rcf, cx
    if (rcf) {
        static unsigned char map[] = { 0, EINVFNC, ENOFILE, ENOPATH, EMFILE, EACCES, EBADF, ECONTR, ENOMEM, EINVMEM,
                                       EINVENV, ENOEXEC, EINVACC, EINVDAT };
        _doserrno = rax;
        errno = rax < 14 ? map[rax] : EINVAL;
        return -1;
    }
    _AH = 0x4D;
    __int__(0x21);
    return _AX & 0xFF;
}

static unsigned char _fcb1[16], _fcb2[16];

static int _runprog(const char *path, char *const argv[], char *const envp[])
{
    struct { unsigned env; unsigned toff, tseg; unsigned f1off, f1seg; unsigned f2off, f2seg; } pb;
    char tail[130];
    char far *tp;
    char far *ep = 0;
    void far *eblock = 0;
    int i, n = 0, r;
    /* command tail: " arg1 arg2", length byte first, CR last */
    for (i = 1; argv && argv[i]; i++) {
        const char *a = argv[i];
        if (n < 126) tail[1 + n++] = ' ';
        while (*a && n < 126) tail[1 + n++] = *a++;
    }
    tail[0] = (char)n;
    tail[1 + n] = '\r';
    /* environment block: paragraph aligned copy of envp */
    pb.env = 0;
    if (!envp) envp = environ;
    if (envp) {
        unsigned long el = 1;
        for (i = 0; envp[i]; i++) el += strlen(envp[i]) + 1;
        el += 2 + strlen(path) + 1;
        eblock = farmalloc(el + 16);
        if (eblock) {
            unsigned seg = FP_SEG(eblock) + ((FP_OFF(eblock) + 15) >> 4);
            ep = (char far *)MK_FP(seg, 0);
            pb.env = seg;
            for (i = 0; envp[i]; i++) {
                const char *s = envp[i];
                while (*s) *ep++ = *s++;
                *ep++ = 0;
            }
            *ep++ = 0;
            *ep++ = 1; *ep++ = 0;
            { const char *s = path; while (*s) *ep++ = *s++; *ep++ = 0; }
        }
    }
    tp = (char far *)tail;
    pb.toff = FP_OFF(tp); pb.tseg = FP_SEG(tp);
    memset(_fcb1, 0, sizeof _fcb1);
    memset(_fcb2, 0, sizeof _fcb2);
    tp = (char far *)_fcb1; pb.f1off = FP_OFF(tp); pb.f1seg = FP_SEG(tp);
    tp = (char far *)_fcb2; pb.f2off = FP_OFF(tp); pb.f2seg = FP_SEG(tp);
    fflush(stdout);
    fflush(stderr);
    r = _dosexec(path, (void far *)&pb);
    if (eblock) farfree(eblock);
    return r;
}
#endif

/* run via the command interpreter (batch files, system()) */
static int _runshell(const char *cmdline, char *const envp[])
{
    char *argv[4];
    const char *comspec = getenv("COMSPEC");
#if defined(__WIN64__)
    if (!comspec) comspec = "cmd.exe";
#else
    if (!comspec) comspec = "\\COMMAND.COM";
#endif
    argv[0] = (char *)comspec;
    argv[1] = "/c";
    argv[2] = (char *)cmdline;
    argv[3] = 0;
    return _runprog(comspec, argv, envp);
}

static int _spawn(int mode, const char *name, char *const argv[], char *const envp[], int usePath)
{
    char buf[160];
    int r;
    if (mode != P_WAIT && mode != P_OVERLAY) { errno = EINVAL; return -1; }
    if (!_findprog(buf, name, usePath)) { errno = ENOENT; return -1; }
    if (_isbat(buf)) {
        char cmd[200];
        int i;
        strcpy(cmd, buf);
        for (i = 1; argv && argv[i] && strlen(cmd) + strlen(argv[i]) + 2 < sizeof cmd; i++) { strcat(cmd, " "); strcat(cmd, argv[i]); }
        r = _runshell(cmd, envp);
    } else r = _runprog(buf, argv, envp);
    if (mode == P_OVERLAY && r != -1) exit(r);
    return r;
}

int spawnv(int mode, char *path, char *argv[]) { return _spawn(mode, path, argv, 0, 0); }
int spawnve(int mode, char *path, char *argv[], char *envp[]) { return _spawn(mode, path, argv, envp, 0); }
int spawnvp(int mode, char *path, char *argv[]) { return _spawn(mode, path, argv, 0, 1); }
int spawnvpe(int mode, char *path, char *argv[], char *envp[]) { return _spawn(mode, path, argv, envp, 1); }

/* the list forms collect their arguments (and the environment pointer of the -e forms) */
#define MAXLARGS 64
#define COLLECT(first, withEnv)                                              \
    char *args[MAXLARGS + 1];                                                \
    char **envp = 0;                                                         \
    int n = 0;                                                               \
    va_list ap;                                                              \
    va_start(ap, first);                                                     \
    args[n++] = first;                                                       \
    if (first) {                                                             \
        char *a;                                                             \
        while ((a = va_arg(ap, char *)) != 0 && n < MAXLARGS) args[n++] = a; \
    }                                                                        \
    args[n] = 0;                                                             \
    if (withEnv) envp = va_arg(ap, char **);                                 \
    va_end(ap)

int spawnl(int mode, char *path, char *arg0, ...) { COLLECT(arg0, 0); return _spawn(mode, path, args, envp, 0); }
int spawnlp(int mode, char *path, char *arg0, ...) { COLLECT(arg0, 0); return _spawn(mode, path, args, envp, 1); }
int spawnle(int mode, char *path, char *arg0, ...) { COLLECT(arg0, 1); return _spawn(mode, path, args, envp, 0); }
int spawnlpe(int mode, char *path, char *arg0, ...) { COLLECT(arg0, 1); return _spawn(mode, path, args, envp, 1); }
int execl(char *path, char *arg0, ...) { COLLECT(arg0, 0); return _spawn(P_OVERLAY, path, args, envp, 0); }
int execlp(char *path, char *arg0, ...) { COLLECT(arg0, 0); return _spawn(P_OVERLAY, path, args, envp, 1); }
int execle(char *path, char *arg0, ...) { COLLECT(arg0, 1); return _spawn(P_OVERLAY, path, args, envp, 0); }
int execlpe(char *path, char *arg0, ...) { COLLECT(arg0, 1); return _spawn(P_OVERLAY, path, args, envp, 1); }

int execv(char *path, char *argv[]) { return _spawn(P_OVERLAY, path, argv, 0, 0); }
int execve(char *path, char *argv[], char *envp[]) { return _spawn(P_OVERLAY, path, argv, envp, 0); }
int execvp(char *path, char *argv[]) { return _spawn(P_OVERLAY, path, argv, 0, 1); }
int execvpe(char *path, char *argv[], char *envp[]) { return _spawn(P_OVERLAY, path, argv, envp, 1); }

int system(const char *command)
{
    if (!command) {
        const char *c = getenv("COMSPEC");
        return c && access(c, 0) == 0;
    }
    return _runshell(command, 0);
}
