/* dosx.c - more Turbo C library functions: file name parsing, temporary names,
   signals, critical-error and Ctrl-Break handlers, absolute disk and FCB access */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <dir.h>
#include <dos.h>
#include <io.h>
#include <errno.h>
#include <signal.h>
#include <setjmp.h>
#include <ctype.h>
#if defined(__WIN64__)
#include <_win64.h>
#endif

extern int _doserrno;

/* ---------------------------------------------------------------- fnsplit / fnmerge */
int fnsplit(const char *path, char *drive, char *dir, char *name, char *ext)
{
    const char *p = path, *lastSep = 0, *dot = 0, *base;
    int flags = 0;
    size_t n;
    while (*p == ' ') p++;
    if (drive) *drive = 0;
    if (dir) *dir = 0;
    if (name) *name = 0;
    if (ext) *ext = 0;
    if (p[0] && p[1] == ':') {
        flags |= DRIVE;
        if (drive) { drive[0] = p[0]; drive[1] = ':'; drive[2] = 0; }
        p += 2;
    }
    for (base = p; *base; base++) if (*base == '\\' || *base == '/') lastSep = base;
    if (lastSep) {
        flags |= DIRECTORY;
        n = (size_t)(lastSep - p + 1);
        if (n > MAXDIR - 1) n = MAXDIR - 1;
        if (dir) { memcpy(dir, p, n); dir[n] = 0; }
        p = lastSep + 1;
    }
    for (base = p; *base; base++) if (*base == '.') dot = base;
    if (dot && (dot == p || (dot == p + 1 && *p == '.'))) dot = 0;    /* "." and ".." are names */
    n = dot ? (size_t)(dot - p) : strlen(p);
    if (n) {
        flags |= FILENAME;
        if (n > MAXFILE - 1) n = MAXFILE - 1;
        if (name) { memcpy(name, p, n); name[n] = 0; }
    }
    if (dot) {
        flags |= EXTENSION;
        n = strlen(dot);
        if (n > MAXEXT - 1) n = MAXEXT - 1;
        if (ext) { memcpy(ext, dot, n); ext[n] = 0; }
    }
    for (p = path; *p; p++) if (*p == '*' || *p == '?') { flags |= WILDCARDS; break; }
    return flags;
}

void fnmerge(char *path, const char *drive, const char *dir, const char *name, const char *ext)
{
    *path = 0;
    if (drive && *drive) {
        path[0] = drive[0];
        path[1] = ':';
        path[2] = 0;
    }
    if (dir && *dir) {
        size_t n;
        strcat(path, dir);
        n = strlen(path);
        if (path[n - 1] != '\\' && path[n - 1] != '/') strcat(path, "\\");
    }
    if (name) strcat(path, name);
    if (ext && *ext) {
        if (*ext != '.') strcat(path, ".");
        strcat(path, ext);
    }
}

/* ---------------------------------------------------------------- temporary names, messages */
char *mktemp(char *templat)
{
    size_t n = strlen(templat);
    char *x;
    int i, c;
    if (n < 6 || strcmp(templat + n - 6, "XXXXXX") != 0) return 0;
    x = templat + n - 6;
    for (c = 'A'; c <= 'Z'; c++) {
        for (i = 0; i < 1000; i++) {
            unsigned v = i;
            int k;
            x[0] = (char)c;
            x[1] = 'A';
            for (k = 5; k >= 2; k--) { x[k] = (char)('0' + v % 10); v /= 10; }
            if (access(templat, 0) != 0) return templat;
        }
    }
    return 0;
}

char *_strerror(const char *s)
{
    static char buf[96];
    const char *m = strerror(errno);
    buf[0] = 0;
    if (s && *s) {
        strncat(buf, s, 60);
        strcat(buf, ": ");
    }
    strncat(buf, m, sizeof buf - strlen(buf) - 2);
    strcat(buf, "\n");
    return buf;
}

/* ---------------------------------------------------------------- signals */
static _sighandler _sigtab[23];
static int _sigindex(int sig) { return sig >= 0 && sig < 23 ? sig : -1; }

#if defined(__WIN64__)
BOOL SetConsoleCtrlHandler(void *fn, BOOL add);
static BOOL _ctrlc(DWORD type)
{
    _sighandler h;
    if (type != 0 && type != 1) return 0;
    h = _sigtab[SIGINT];
    if (h == SIG_IGN) return 1;
    if (h == SIG_DFL || h == SIG_ERR) return 0;
    _sigtab[SIGINT] = SIG_DFL;
    h(SIGINT);
    return 1;
}
static void _hookint(int on) { SetConsoleCtrlHandler((void *)_ctrlc, on); }
#else
static int _int23hooked;
static void interrupt _int23(void)
{
    _sighandler h = _sigtab[SIGINT];
    if (h == SIG_IGN) return;
    if (h == SIG_DFL || h == SIG_ERR) _exit(3);
    _sigtab[SIGINT] = SIG_DFL;     /* ANSI: the handler is reset before the call */
    h(SIGINT);
}
static void _hookint(int on)
{
    if (on && !_int23hooked) { setvect(0x23, _int23); _int23hooked = 1; }
}
#endif

_sighandler signal(int sig, _sighandler func)
{
    _sighandler old;
    int i = _sigindex(sig);
    if (i < 0 || (sig != SIGINT && sig != SIGILL && sig != SIGFPE && sig != SIGSEGV && sig != SIGTERM && sig != SIGABRT)) {
        errno = EINVAL;
        return SIG_ERR;
    }
    old = _sigtab[i];
    _sigtab[i] = func;
    if (sig == SIGINT) _hookint(1);
    return old;
}

int raise(int sig)
{
    _sighandler h;
    int i = _sigindex(sig);
    if (i < 0) return 1;
    h = _sigtab[i];
    if (h == SIG_IGN) return 0;
    if (h == SIG_DFL || h == SIG_ERR) {
        if (sig == SIGABRT) fputs("Abnormal program termination\n", stderr);
        _exit(3);
    }
    _sigtab[i] = SIG_DFL;
    h(sig);
    return 0;
}

#if !defined(__WIN64__)
/* ---------------------------------------------------------------- Ctrl-Break, critical errors */
static int (*_cbrkfn)(void);
static void interrupt _int23b(void)
{
    if (_cbrkfn && !(*_cbrkfn)()) _exit(3);
}
void ctrlbrk(int (*handler)(void))
{
    _cbrkfn = handler;
    setvect(0x23, _int23b);
}

static int (*_hardfn)();
static jmp_buf _hardjb;
static int _hardval, _hardjumped;
static void interrupt _int24(unsigned bp, unsigned di, unsigned si, unsigned ds, unsigned es, unsigned dx, unsigned cx,
                             unsigned bx, unsigned ax)
{
    int r;
    (void)ds; (void)es; (void)dx; (void)cx; (void)bx;
    _hardjumped = 0;
    setjmp(_hardjb);
    if (_hardjumped) r = _hardval;
    else r = _hardfn ? (*_hardfn)(di, ax, bp, si) : 3;
    ax = (ax & 0xFF00) | (r & 0xFF);
}
void harderr(int (*handler)())
{
    _hardfn = handler;
    setvect(0x24, (void interrupt (*)())_int24);
}
void hardresume(int axret) { _hardval = axret; _hardjumped = 1; longjmp(_hardjb, 1); }
/* returning straight to the program is approximated by failing the DOS call (DOS 3.1+) */
void hardretn(int retn) { (void)retn; _hardval = 3; _hardjumped = 1; longjmp(_hardjb, 1); }

/* ---------------------------------------------------------------- extended error */
int dosexterr(struct DOSERROR *e)
{
    unsigned ax, bx, cx;
    asm push si
    asm push di
    asm push bp
    asm push ds
    asm push es
    asm mov ah, 59h
    asm xor bx, bx
    asm int 21h
    asm pop es
    asm pop ds
    asm pop bp
    asm pop di
    asm pop si
    ax = _AX; bx = _BX; cx = _CX;
    e->exterror = ax;
    ((char *)e)[sizeof(int)] = (char)(bx >> 8);      /* class (named eclass in C++) */
    e->action = (char)bx;
    e->locus = (char)(cx >> 8);
    return ax;
}

/* ---------------------------------------------------------------- absolute disk access */
int absread(int drive, int nsects, int lsect, void *buffer)
{
    void far *b = (void far *)buffer;
    unsigned bs = FP_SEG(b), bo = FP_OFF(b), r, cf;
    asm push si
    asm push di
    asm push bp
    asm push ds
    asm mov al, byte ptr drive
    asm mov cx, nsects
    asm mov dx, lsect
    asm mov bx, bs
    asm push bx
    asm mov bx, bo
    asm pop ds
    asm int 25h
    asm sbb cx, cx
    asm popf
    asm pop ds
    asm pop bp
    asm pop di
    asm pop si
    asm mov r, ax
    asm mov cf, cx
    if (cf) { _doserrno = r; errno = EINVAL; return -1; }
    return 0;
}

int abswrite(int drive, int nsects, int lsect, void *buffer)
{
    void far *b = (void far *)buffer;
    unsigned bs = FP_SEG(b), bo = FP_OFF(b), r, cf;
    asm push si
    asm push di
    asm push bp
    asm push ds
    asm mov al, byte ptr drive
    asm mov cx, nsects
    asm mov dx, lsect
    asm mov bx, bs
    asm push bx
    asm mov bx, bo
    asm pop ds
    asm int 26h
    asm sbb cx, cx
    asm popf
    asm pop ds
    asm pop bp
    asm pop di
    asm pop si
    asm mov r, ax
    asm mov cf, cx
    if (cf) { _doserrno = r; errno = EINVAL; return -1; }
    return 0;
}
/* ---------------------------------------------------------------- FCB functions */
static int _fcbrw(int ah, struct fcb *f, int rcnt)
{
    struct fcb far *ff = (struct fcb far *)f;
    unsigned fs = FP_SEG(ff), fo = FP_OFF(ff), r, fnc = (unsigned)ah << 8;
    asm push ds
    asm mov cx, rcnt
    asm mov dx, fo
    asm mov ax, fs
    asm mov ds, ax
    asm mov ax, fnc
    asm int 21h
    asm pop ds
    asm mov r, ax
    return r & 0xFF;
}
int randbrd(struct fcb *f, int rcnt) { return _fcbrw(0x27, f, rcnt); }
int randbwr(struct fcb *f, int rcnt) { return _fcbrw(0x28, f, rcnt); }

char *parsfnm(const char *cmdline, struct fcb *f, int opt)
{
    char far *c = (char far *)cmdline;
    struct fcb far *ff = (struct fcb far *)f;
    unsigned cseg = FP_SEG(c), co = FP_OFF(c), fs = FP_SEG(ff), fo = FP_OFF(ff), r, nsi;
    unsigned fnc = 0x2900 | (opt & 0xFF);
    asm push si
    asm push di
    asm push ds
    asm push es
    asm mov di, fo
    asm mov ax, fs
    asm mov es, ax
    asm mov si, co
    asm mov ax, cseg
    asm mov ds, ax
    asm mov ax, fnc
    asm int 21h
    asm mov bx, si
    asm pop es
    asm pop ds
    asm pop di
    asm pop si
    asm mov r, ax
    asm mov nsi, bx
    if ((r & 0xFF) == 0xFF) return 0;
    return (char *)cmdline + (nsi - co);
}

/* function versions of the port and interrupt-flag macros */
#undef inportb
#undef inport
#undef outportb
#undef outport
#undef enable
#undef disable
unsigned char (inportb)(int port) { return __inportb__(port); }
int (inport)(int port) { return __inport__(port); }
void (outportb)(int port, unsigned char value) { __outportb__(port, value); }
void (outport)(int port, int value) { __outport__(port, value); }
void (enable)(void) { __enable__(); }
void (disable)(void) { __disable__(); }

#else

/* ---------------------------------------------------------------- Windows equivalents */
static int (*_cbrkfn)(void);
static BOOL _ctrlbrkw(DWORD type)
{
    if (type != 0 && type != 1) return 0;
    if (_cbrkfn && !(*_cbrkfn)()) _exit(3);
    return 1;
}
void ctrlbrk(int (*handler)(void)) { _cbrkfn = handler; SetConsoleCtrlHandler((void *)_ctrlbrkw, 1); }
#undef enable
#undef disable
void (enable)(void) { }
void (disable)(void) { }
void harderr(int (*handler)()) { (void)handler; }
void hardresume(int axret) { (void)axret; }
void hardretn(int retn) { (void)retn; }
int dosexterr(struct DOSERROR *e)
{
    DWORD err = GetLastError();
    e->exterror = (int)err;
    ((char *)e)[sizeof(int)] = 0;
    e->action = 0;
    e->locus = 0;
    return (int)err;
}
int absread(int drive, int nsects, int lsect, void *buffer) { (void)drive; (void)nsects; (void)lsect; (void)buffer; errno = EINVAL; return -1; }
int abswrite(int drive, int nsects, int lsect, void *buffer) { (void)drive; (void)nsects; (void)lsect; (void)buffer; errno = EINVAL; return -1; }
int randbrd(struct fcb *f, int rcnt) { (void)f; (void)rcnt; return 1; }
int randbwr(struct fcb *f, int rcnt) { (void)f; (void)rcnt; return 1; }
char *parsfnm(const char *cmdline, struct fcb *f, int opt)
{
    /* fill the FCB name fields from the first file name in the text */
    const char *p = cmdline;
    int i;
    (void)opt;
    while (*p == ' ' || *p == '\t') p++;
    memset(f->fcb_name, ' ', 8);
    memset(f->fcb_ext, ' ', 3);
    f->fcb_drive = 0;
    if (p[0] && p[1] == ':') { f->fcb_drive = (char)(toupper(p[0]) - 'A' + 1); p += 2; }
    for (i = 0; *p && *p != '.' && *p != ' ' && *p != '\t' && i < 8; p++) f->fcb_name[i++] = (char)toupper(*p);
    while (*p && *p != '.' && *p != ' ' && *p != '\t') p++;
    if (*p == '.') {
        p++;
        for (i = 0; *p && *p != ' ' && *p != '\t' && i < 3; p++) f->fcb_ext[i++] = (char)toupper(*p);
    }
    return (char *)p;
}
#endif
