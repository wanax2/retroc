/* dos.c - DOS and BIOS service wrappers */
#include <dos.h>
#include <dir.h>
#include <bios.h>
#include <errno.h>
#include <string.h>
#include <time.h>

#if !defined(__WIN64__)

int int86(int intno, union REGS *in, union REGS *out)
{
    struct SREGS s;
    segread(&s);
    return int86x(intno, in, out, &s);
}

int intdos(union REGS *in, union REGS *out) { return int86(0x21, in, out); }
int intdosx(union REGS *in, union REGS *out, struct SREGS *s) { return int86x(0x21, in, out, s); }

void segread(struct SREGS *s)
{
    s->es = _ES;
    s->cs = _CS;
    s->ss = _SS;
    s->ds = _DS;
}

void intr(int intno, struct REGPACK *p)
{
    union REGS r;
    struct SREGS s;
    r.x.ax = p->r_ax; r.x.bx = p->r_bx; r.x.cx = p->r_cx; r.x.dx = p->r_dx;
    r.x.si = p->r_si; r.x.di = p->r_di;
    segread(&s);
    s.ds = p->r_ds; s.es = p->r_es;
    int86x(intno, &r, &r, &s);
    p->r_ax = r.x.ax; p->r_bx = r.x.bx; p->r_cx = r.x.cx; p->r_dx = r.x.dx;
    p->r_si = r.x.si; p->r_di = r.x.di; p->r_ds = s.ds; p->r_es = s.es; p->r_flags = r.x.flags;
}

int bdos(int dosfun, unsigned dosdx, unsigned dosal)
{
    union REGS r;
    r.h.ah = dosfun; r.h.al = dosal; r.x.dx = dosdx;
    intdos(&r, &r);
    return r.x.ax;
}

int bdosptr(int dosfun, void *argument, unsigned dosal)
{
    union REGS r;
    struct SREGS sr;
    segread(&sr);
    r.h.ah = dosfun; r.h.al = dosal; r.x.dx = FP_OFF(argument); sr.ds = FP_SEG(argument);
    intdosx(&r, &r, &sr);
    if (r.x.cflag) { _doserrno = r.x.ax; errno = EINVAL; return -1; }
    return r.x.ax;
}

void getdate(struct date *d)
{
    union REGS r;
    r.h.ah = 0x2A;
    intdos(&r, &r);
    d->da_year = r.x.cx;
    d->da_mon = r.h.dh;
    d->da_day = r.h.dl;
}

void setdate(struct date *d)
{
    union REGS r;
    r.h.ah = 0x2B; r.x.cx = d->da_year; r.h.dh = d->da_mon; r.h.dl = d->da_day;
    intdos(&r, &r);
}

void gettime(struct time *t)
{
    union REGS r;
    r.h.ah = 0x2C;
    intdos(&r, &r);
    t->ti_hour = r.h.ch; t->ti_min = r.h.cl; t->ti_sec = r.h.dh; t->ti_hund = r.h.dl;
}

void settime(struct time *t)
{
    union REGS r;
    r.h.ah = 0x2D; r.h.ch = t->ti_hour; r.h.cl = t->ti_min; r.h.dh = t->ti_sec; r.h.dl = t->ti_hund;
    intdos(&r, &r);
}

long biostime(int cmd, long newtime)
{
    union REGS r;
    r.h.ah = cmd;
    if (cmd == 1) { r.x.cx = (unsigned)(newtime >> 16); r.x.dx = (unsigned)newtime; }
    int86(0x1A, &r, &r);
    return ((long)r.x.cx << 16) | r.x.dx;
}

static unsigned long _ticks(void) { return (unsigned long)biostime(0, 0L); }

void delay(unsigned ms)
{
    /* timer tick resolution (55ms); busy-wait on the BIOS tick counter */
    unsigned long start = _ticks();
    unsigned long n = ((unsigned long)ms * 182UL + 9999UL) / 10000UL;
    while (_ticks() - start < n) ;
}

void sleep(unsigned seconds)
{
    unsigned long start = _ticks();
    unsigned long n = (unsigned long)seconds * 182UL / 10UL;
    while (_ticks() - start < n) ;
}

void sound(unsigned freq)
{
    unsigned div;
    if (freq < 19) freq = 19;
    div = (unsigned)(1193180UL / freq);
    outportb(0x43, 0xB6);
    outportb(0x42, div & 0xFF);
    outportb(0x42, div >> 8);
    outportb(0x61, inportb(0x61) | 3);
}

void nosound(void) { outportb(0x61, inportb(0x61) & 0xFC); }

void interrupt (*getvect(int n))()
{
    unsigned seg, off;
    _AL = n;
    _AH = 0x35;
    __int__(0x21);
    off = _BX;
    seg = _ES;
    return (void interrupt (*)())MK_FP(seg, off);
}

void setvect(int n, void interrupt (*isr)())
{
    unsigned seg = FP_SEG(isr), off = FP_OFF(isr);
    _DX = off;
    _AL = n;
    _AH = 0x25;
    _BX = _DS;
    _DS = seg;
    __int__(0x21);
    _DS = _BX;
}

int getcbrk(void) { union REGS r; r.x.ax = 0x3300; intdos(&r, &r); return r.h.dl; }
int setcbrk(int v) { union REGS r; r.x.ax = 0x3301; r.h.dl = v; intdos(&r, &r); return v; }
int getverify(void) { union REGS r; r.h.ah = 0x54; intdos(&r, &r); return r.h.al; }
void setverify(int v) { union REGS r; r.h.ah = 0x2E; r.h.al = v; r.h.dl = 0; intdos(&r, &r); }

void getdfree(unsigned char drive, struct dfree *t)
{
    union REGS r;
    r.h.ah = 0x36; r.h.dl = drive;
    intdos(&r, &r);
    t->df_sclus = r.x.ax; t->df_avail = r.x.bx; t->df_bsec = r.x.cx; t->df_total = r.x.dx;
}

char far *getdta(void)
{
    union REGS r;
    struct SREGS s;
    r.h.ah = 0x2F;
    segread(&s);
    intdosx(&r, &r, &s);
    return (char far *)MK_FP(s.es, r.x.bx);
}

void setdta(char far *dta)
{
    union REGS r;
    struct SREGS s;
    segread(&s);
    r.h.ah = 0x1A;
    r.x.dx = FP_OFF(dta);
    s.ds = FP_SEG(dta);
    intdosx(&r, &r, &s);
}

int findfirst(const char *path, struct ffblk *f, int attrib)
{
    union REGS r;
    char far *old = getdta();
    setdta((char far *)f);
    struct SREGS sr;
    segread(&sr);
    r.h.ah = 0x4E; r.x.cx = attrib; r.x.dx = FP_OFF(path); sr.ds = FP_SEG(path);
    intdosx(&r, &r, &sr);
    setdta(old);
    if (r.x.cflag) { _doserrno = r.x.ax; errno = ENOENT; return -1; }
    return 0;
}

int findnext(struct ffblk *f)
{
    union REGS r;
    char far *old = getdta();
    setdta((char far *)f);
    r.h.ah = 0x4F;
    intdos(&r, &r);
    setdta(old);
    if (r.x.cflag) { _doserrno = r.x.ax; errno = ENMFILE; return -1; }
    return 0;
}

static int _dirop(int fn, const char *path)
{
    union REGS r;
    struct SREGS sr;
    segread(&sr);
    r.h.ah = fn; r.x.dx = FP_OFF(path); sr.ds = FP_SEG(path);
    intdosx(&r, &r, &sr);
    if (r.x.cflag) { _doserrno = r.x.ax; errno = ENOENT; return -1; }
    return 0;
}
int mkdir(const char *path) { return _dirop(0x39, path); }
int rmdir(const char *path) { return _dirop(0x3A, path); }
int chdir(const char *path) { return _dirop(0x3B, path); }

int getdisk(void) { union REGS r; r.h.ah = 0x19; intdos(&r, &r); return r.h.al; }
int setdisk(int d) { union REGS r; r.h.ah = 0x0E; r.h.dl = d; intdos(&r, &r); return r.h.al; }

int getcurdir(int drive, char *dir)
{
    union REGS r;
    struct SREGS sr;
    segread(&sr);
    r.h.ah = 0x47; r.h.dl = drive; r.x.si = FP_OFF(dir); sr.ds = FP_SEG(dir);
    intdosx(&r, &r, &sr);
    return r.x.cflag ? -1 : 0;
}

char *getcwd(char *buf, int len)
{
    char tmp[68];
    int d = getdisk();
    if (getcurdir(0, tmp)) return 0;
    if (!buf) { extern void *malloc(unsigned); buf = (char *)malloc(len); if (!buf) return 0; }
    if ((int)strlen(tmp) + 4 > len) { errno = ERANGE; return 0; }
    buf[0] = (char)('A' + d); buf[1] = ':'; buf[2] = '\\';
    strcpy(buf + 3, tmp);
    return buf;
}

int biosequip(void) { union REGS r; int86(0x11, &r, &r); return r.x.ax; }
int biosmemory(void) { union REGS r; int86(0x12, &r, &r); return r.x.ax; }

int bioskey(int cmd)
{
    union REGS r;
    r.h.ah = cmd;
    int86(0x16, &r, &r);
    if (cmd == 1 && (r.x.flags & 0x40)) return 0;
    return r.x.ax;
}

int biosprint(int cmd, int abyte, int port)
{
    union REGS r;
    r.h.ah = cmd; r.h.al = abyte; r.x.dx = port;
    int86(0x17, &r, &r);
    return r.h.ah;
}

int bioscom(int cmd, char abyte, int port)
{
    union REGS r;
    r.h.ah = cmd; r.h.al = abyte; r.x.dx = port;
    int86(0x14, &r, &r);
    return r.x.ax;
}

int biosdisk(int cmd, int drive, int head, int track, int sector, int nsects, void *buffer)
{
    union REGS r;
    struct SREGS s;
    segread(&s);
    r.h.ah = cmd; r.h.al = nsects; r.h.ch = track; r.h.cl = sector | ((track >> 2) & 0xC0);
    r.h.dh = head; r.h.dl = drive; r.x.bx = FP_OFF(buffer); s.es = FP_SEG(buffer);
    int86x(0x13, &r, &r, &s);
    return r.h.ah;
}

void keep(unsigned char status, unsigned size)
{
    _DX = size;
    _AL = status;
    _AH = 0x31;
    __int__(0x21);
}

static int _days[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };

long dostounix(struct date *d, struct time *t)
{
    int y = d->da_year - 1970;
    long days = y * 365L + (y + 1) / 4 + _days[d->da_mon - 1] + d->da_day - 1;
    if ((d->da_year & 3) == 0 && d->da_mon > 2) days++;
    return ((days * 24L + t->ti_hour) * 60L + t->ti_min) * 60L + t->ti_sec + timezone;
}

void unixtodos(long tm, struct date *d, struct time *t)
{
    struct tm *p = gmtime(&tm);
    d->da_year = p->tm_year + 1900; d->da_mon = p->tm_mon + 1; d->da_day = p->tm_mday;
    t->ti_hour = p->tm_hour; t->ti_min = p->tm_min; t->ti_sec = p->tm_sec; t->ti_hund = 0;
}

#endif /* !__WIN64__ */
