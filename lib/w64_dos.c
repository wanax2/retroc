/* w64_dos.c - dos.h / dir.h / bios.h services on Windows */
#include <dos.h>
#include <dir.h>
#include <bios.h>
#include <conio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <time.h>
#if defined(__WIN64__)
#include <_win64.h>

extern int _winerr(void);

void getdate(struct date *d)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    d->da_year = st.wYear; d->da_mon = (char)st.wMonth; d->da_day = (char)st.wDay;
}
void setdate(struct date *d)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    st.wYear = d->da_year; st.wMonth = d->da_mon; st.wDay = d->da_day;
    SetLocalTime(&st);
}
void gettime(struct time *t)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    t->ti_hour = (unsigned char)st.wHour; t->ti_min = (unsigned char)st.wMinute;
    t->ti_sec = (unsigned char)st.wSecond; t->ti_hund = (unsigned char)(st.wMilliseconds / 10);
}
void settime(struct time *t)
{
    SYSTEMTIME st;
    GetLocalTime(&st);
    st.wHour = t->ti_hour; st.wMinute = t->ti_min; st.wSecond = t->ti_sec; st.wMilliseconds = t->ti_hund * 10;
    SetLocalTime(&st);
}

/* BIOS tick count (18.2 Hz since midnight) */
static long _tickofs;
long biostime(int cmd, long newtime)
{
    SYSTEMTIME st;
    long ms, ticks;
    GetLocalTime(&st);
    ms = ((st.wHour * 60L + st.wMinute) * 60L + st.wSecond) * 1000L + st.wMilliseconds;
    ticks = (long)((long long)ms * 1193180 / 65536 / 1000);
    if (cmd == 1) { _tickofs = newtime - ticks; return newtime; }
    return ticks + _tickofs;
}

void delay(unsigned ms) { Sleep(ms); }
void sleep(unsigned seconds) { Sleep(seconds * 1000UL); }

static unsigned _sndfreq;
void sound(unsigned freq) { _sndfreq = freq; }
void nosound(void) { _sndfreq = 0; }

void geninterrupt(int intno) { (void)intno; }
static unsigned char _port61, _pitlo, _pithi, _pitphase;
unsigned char inportb(int port) { if (port == 0x61) return _port61; return 0xFF; }
int inport(int port) { return inportb(port) | (inportb(port + 1) << 8); }
void outportb(int port, unsigned char v)
{
    /* programs that drive the PC speaker directly: PIT channel 2 divisor + port 61h gate */
    if (port == 0x42) { if (_pitphase) _pithi = v; else _pitlo = v; _pitphase ^= 1; }
    else if (port == 0x43) _pitphase = 0;
    else if (port == 0x61) {
        _port61 = v;
        if ((v & 3) == 3) { unsigned d = _pitlo | (_pithi << 8); if (d) sound((unsigned)(1193180L / d)); }
        else nosound();
    }
}
void outport(int port, int v) { outportb(port, (unsigned char)v); outportb(port + 1, (unsigned char)(v >> 8)); }

void interrupt (*getvect(int n))() { (void)n; return 0; }
void setvect(int n, void interrupt (*isr)()) { (void)n; (void)isr; }

void segread(struct SREGS *s) { s->cs = s->ds = s->es = s->ss = 0; }

/* a small emulation of the most common BIOS and DOS services, for old code that calls int86() */
int int86(int intno, union REGS *in, union REGS *out)
{
    union REGS r = *in;
    r.x.cflag = 0;
    if (intno == 0x10) {
        switch (r.h.ah) {
        case 0x00: textmode(C80); clrscr(); break;
        case 0x02: gotoxy(r.h.dl + 1, r.h.dh + 1); break;
        case 0x03: r.h.dl = wherex() - 1; r.h.dh = wherey() - 1; r.x.cx = 0x0607; break;
        case 0x09: case 0x0A: {
            int x = wherex(), y = wherey(), n = r.x.cx;
            if (r.h.ah == 0x09) textattr(r.h.bl);
            while (n-- > 0) putch(r.h.al);
            gotoxy(x, y);
            break;
        }
        case 0x0E: putch(r.h.al); break;
        case 0x0F: r.h.al = 3; r.h.ah = 80; r.h.bh = 0; break;
        }
    } else if (intno == 0x16) {
        switch (r.h.ah & 0xEF) {
        case 0x00: r.x.ax = bioskey(0); break;
        case 0x01: r.x.ax = bioskey(1); if (!r.x.ax) r.x.flags |= 0x40; else r.x.flags &= ~0x40; break;
        case 0x02: r.x.ax = bioskey(2); break;
        }
    } else if (intno == 0x21) {
        switch (r.h.ah) {
        case 0x01: r.h.al = getche(); break;
        case 0x02: putch(r.h.dl); break;
        case 0x06: if (r.h.dl != 0xFF) putch(r.h.dl); else if (kbhit()) { r.h.al = getch(); r.x.flags &= ~0x40; } else { r.h.al = 0; r.x.flags |= 0x40; } break;
        case 0x07: case 0x08: r.h.al = getch(); break;
        case 0x0B: r.h.al = kbhit() ? 0xFF : 0; break;
        case 0x19: r.h.al = getdisk(); break;
        case 0x2A: { struct date d; getdate(&d); r.x.cx = d.da_year; r.h.dh = d.da_mon; r.h.dl = d.da_day; r.h.al = 0; break; }
        case 0x2C: { struct time t; gettime(&t); r.h.ch = t.ti_hour; r.h.cl = t.ti_min; r.h.dh = t.ti_sec; r.h.dl = t.ti_hund; break; }
        case 0x30: r.h.al = 5; r.h.ah = 0; break;
        case 0x4C: exit(r.h.al);
        default: r.x.cflag = 1; r.x.ax = 1; break;
        }
    } else if (intno == 0x1A && r.h.ah == 0) {
        long t = biostime(0, 0L);
        r.x.cx = (unsigned short)(t >> 16); r.x.dx = (unsigned short)t; r.h.al = 0;
    } else r.x.cflag = 1;
    *out = r;
    return r.x.ax;
}
int int86x(int intno, union REGS *in, union REGS *out, struct SREGS *s) { (void)s; return int86(intno, in, out); }
int intdos(union REGS *in, union REGS *out) { return int86(0x21, in, out); }
int intdosx(union REGS *in, union REGS *out, struct SREGS *s) { (void)s; return int86(0x21, in, out); }
void intr(int intno, struct REGPACK *p)
{
    union REGS r;
    r.x.ax = p->r_ax; r.x.bx = p->r_bx; r.x.cx = p->r_cx; r.x.dx = p->r_dx; r.x.si = p->r_si; r.x.di = p->r_di;
    int86(intno, &r, &r);
    p->r_ax = r.x.ax; p->r_bx = r.x.bx; p->r_cx = r.x.cx; p->r_dx = r.x.dx; p->r_si = r.x.si; p->r_di = r.x.di;
    p->r_flags = r.x.flags | r.x.cflag;
}
int bdos(int fn, unsigned dx, unsigned al)
{
    union REGS r;
    r.h.ah = fn; r.h.al = al; r.x.dx = dx;
    return int86(0x21, &r, &r);
}
int bdosptr(int fn, void *arg, unsigned al) { (void)arg; return bdos(fn, 0, al); }

static int _cbrk = 1, _verify;
int getcbrk(void) { return _cbrk; }
int setcbrk(int v) { _cbrk = v; return v; }
int getverify(void) { return _verify; }
void setverify(int v) { _verify = v; }

/* ---------------------------------------------------------------- directories */
int getdisk(void)
{
    char buf[512];
    if (GetCurrentDirectoryA(sizeof buf, buf) >= 2 && buf[1] == ':') return (buf[0] | 0x20) - 'a';
    return 2;
}
int setdisk(int d)
{
    char p[3];
    p[0] = 'A' + d; p[1] = ':'; p[2] = 0;
    SetCurrentDirectoryA(p);
    return 26;
}
int getcurdir(int drive, char *dir)
{
    char buf[512], *p;
    (void)drive;
    if (!GetCurrentDirectoryA(sizeof buf, buf)) return -1;
    p = buf;
    if (p[0] && p[1] == ':') p += 2;
    if (*p == '\\' || *p == '/') p++;
    strcpy(dir, p);
    return 0;
}
char *getcwd(char *buf, int len)
{
    char tmp[512];
    DWORD n = GetCurrentDirectoryA(sizeof tmp, tmp);
    if (!n) { errno = ENOENT; return 0; }
    if (!buf) { if (len < (int)n + 1) len = n + 1; buf = (char *)malloc(len); if (!buf) { errno = ENOMEM; return 0; } }
    if ((int)n + 1 > len) { errno = ERANGE; return 0; }
    strcpy(buf, tmp);
    return buf;
}
int mkdir(const char *path) { if (CreateDirectoryA(path, 0)) return 0; _winerr(); return -1; }
int rmdir(const char *path) { if (RemoveDirectoryA(path)) return 0; _winerr(); return -1; }
int chdir(const char *path) { if (SetCurrentDirectoryA(path)) return 0; _winerr(); return -1; }

void getdfree(unsigned char drive, struct dfree *t)
{
    char root[4];
    DWORD spc, bps, fr, tot;
    root[0] = drive ? 'A' + drive - 1 : 'A' + getdisk(); root[1] = ':'; root[2] = '\\'; root[3] = 0;
    if (!GetDiskFreeSpaceA(root, &spc, &bps, &fr, &tot)) { t->df_sclus = 0xFFFF; return; }
    /* clamp to what 16-bit fields can describe */
    while ((fr > 0xFFFF || tot > 0xFFFF) && spc < 0x8000) { fr >>= 1; tot >>= 1; spc <<= 1; }
    t->df_avail = fr > 0xFFFF ? 0xFFFF : fr;
    t->df_total = tot > 0xFFFF ? 0xFFFF : tot;
    t->df_bsec = bps;
    t->df_sclus = spc;
}

static char _dta[128];
char far *getdta(void) { return _dta; }
void setdta(char far *dta) { (void)dta; }

/* ffblk.ff_reserved holds the search handle (8 bytes) and the attribute mask */
static int _fill(struct ffblk *f, WIN32_FIND_DATAA *fd)
{
    HANDLE h;
    unsigned char mask = (unsigned char)f->ff_reserved[8];
    memcpy(&h, f->ff_reserved, sizeof h);
    for (;;) {
        unsigned a = fd->dwFileAttributes & 0x3F;
        if (!(a & (FA_HIDDEN | FA_SYSTEM | FA_DIREC) & ~mask)) {
            FILETIME lt;
            WORD dd, tt;
            char *name = fd->cFileName;
            if (strlen(name) > 12 && fd->cAlternateFileName[0]) name = fd->cAlternateFileName;
            f->ff_attrib = (char)a;
            FileTimeToLocalFileTime(&fd->ftLastWriteTime, &lt);
            FileTimeToDosDateTime(&lt, &dd, &tt);
            f->ff_fdate = dd; f->ff_ftime = tt;
            f->ff_fsize = (long)fd->nFileSizeLow;
            strncpy(f->ff_name, name, 12);
            f->ff_name[12] = 0;
            return 0;
        }
        if (!FindNextFileA(h, fd)) { FindClose(h); h = 0; memcpy(f->ff_reserved, &h, sizeof h); errno = ENOENT; _doserrno = 18; return -1; }
    }
}
int findfirst(const char *path, struct ffblk *f, int attrib)
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(path, &fd);
    if (h == INVALID_HANDLE_VALUE) { errno = ENOENT; _doserrno = 18; return -1; }
    memcpy(f->ff_reserved, &h, sizeof h);
    f->ff_reserved[8] = (char)attrib;
    return _fill(f, &fd);
}
int findnext(struct ffblk *f)
{
    WIN32_FIND_DATAA fd;
    HANDLE h;
    memcpy(&h, f->ff_reserved, sizeof h);
    if (!h || !FindNextFileA(h, &fd)) {
        if (h) FindClose(h);
        h = 0; memcpy(f->ff_reserved, &h, sizeof h);
        errno = ENOENT; _doserrno = 18; return -1;
    }
    return _fill(f, &fd);
}

/* ---------------------------------------------------------------- BIOS */
int biosequip(void) { return 0x0026; }
int biosmemory(void) { return 640; }
/* BIOS key codes: scan code in the high byte, ASCII in the low byte */
static const char _scan[] =
    "\x00\x1E\x30\x2E\x20\x12\x21\x22\x23\x17\x24\x25\x26\x32\x31\x18\x19\x10\x13\x1F\x14\x16\x2F\x11\x2D\x15\x2C";
static int _biosascii(int c)
{
    int s = 0;
    if (c >= 'a' && c <= 'z') s = _scan[c - 'a' + 1];
    else if (c >= 'A' && c <= 'Z') s = _scan[c - 'A' + 1];
    else if (c >= 1 && c <= 26 && c != 8 && c != 9 && c != 13) s = _scan[c];
    else if (c >= '1' && c <= '9') s = c - '1' + 2;
    else if (c == '0') s = 0x0B;
    else switch (c) {
        case 27: s = 0x01; break; case 13: s = 0x1C; break; case ' ': s = 0x39; break;
        case 8: s = 0x0E; break; case 9: s = 0x0F; break; case '-': s = 0x0C; break;
        case '=': s = 0x0D; break; case '[': s = 0x1A; break; case ']': s = 0x1B; break;
        case ';': s = 0x27; break; case '\'': s = 0x28; break; case '`': s = 0x29; break;
        case '\\': s = 0x2B; break; case ',': s = 0x33; break; case '.': s = 0x34; break; case '/': s = 0x35; break;
    }
    return (s << 8) | (c & 0xFF);
}
static int _bkey = -1;
static int _readkey(void)
{
    int c = getch();
    if (c == 0 || c == 0xE0) return getch() << 8;
    return _biosascii(c);
}
int bioskey(int cmd)
{
    int c;
    if (cmd == 2 || cmd == 0x12) return 0;
    if (cmd == 1 || cmd == 0x11) {
        if (_bkey < 0) { if (!kbhit()) return 0; _bkey = _readkey(); }
        return _bkey;
    }
    if (_bkey >= 0) { c = _bkey; _bkey = -1; return c; }
    return _readkey();
}
int biosprint(int cmd, int abyte, int port) { (void)cmd; (void)abyte; (void)port; return 0x90; }
int bioscom(int cmd, char abyte, int port) { (void)cmd; (void)abyte; (void)port; return 0x8000; }
int biosdisk(int cmd, int drive, int head, int track, int sector, int nsects, void *buffer)
{ (void)cmd; (void)drive; (void)head; (void)track; (void)sector; (void)nsects; (void)buffer; return 1; }

void keep(unsigned char status, unsigned size) { (void)size; exit(status); }
void ctrlbrk(int (*handler)(void)) { (void)handler; }

/* ---------------------------------------------------------------- dos time <-> unix */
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
    time_t tt = tm;
    struct tm *p = gmtime(&tt);
    d->da_year = p->tm_year + 1900; d->da_mon = p->tm_mon + 1; d->da_day = p->tm_mday;
    t->ti_hour = p->tm_hour; t->ti_min = p->tm_min; t->ti_sec = p->tm_sec; t->ti_hund = 0;
}

/* graphics-window keyboard hook used by conio; replaced when graphics.h is linked */
int __bgi_getkey(int wait) { (void)wait; return -1; }

#endif
