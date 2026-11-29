/* io.c - low level DOS handle I/O */
#include <io.h>
#include <fcntl.h>
#include <errno.h>
#include <dos.h>
#include <_rtl.h>
#include <stdarg.h>
#if defined(__WIN64__)
#include <_win64.h>
#endif

int _fmode = O_TEXT;
unsigned _openfd[20] = { O_RDONLY | O_TEXT | O_DEVICE, O_WRONLY | O_TEXT | O_DEVICE, O_WRONLY | O_TEXT | O_DEVICE,
                         O_RDWR | O_BINARY | O_DEVICE, O_WRONLY | O_BINARY | O_DEVICE };

static int _doserror(int code)
{
    static unsigned char map[] = { 0, EINVFNC, ENOFILE, ENOPATH, EMFILE, EACCES, EBADF, ECONTR, ENOMEM, EINVMEM,
                                   EINVENV, EINVFMT, EINVACC, EINVDAT, 0, EINVDRV, ECURDIR, ENOTSAM, ENMFILE };
    _doserrno = code;
    errno = (code >= 0 && code < 19) ? map[code] : EINVAL;
    return -1;
}


#if defined(__WIN64__)
/* ----- Windows: DOS-style integer handles mapped onto Win32 HANDLEs */
static HANDLE _fdh[20];
static int _fdinit;

static void _initfd(void)
{
    if (_fdinit) return;
    _fdinit = 1;
    _fdh[0] = GetStdHandle(STD_INPUT_HANDLE);
    _fdh[1] = GetStdHandle(STD_OUTPUT_HANDLE);
    _fdh[2] = GetStdHandle(STD_ERROR_HANDLE);
    _fdh[3] = INVALID_HANDLE_VALUE;
    _fdh[4] = GetStdHandle(STD_OUTPUT_HANDLE);
}

HANDLE _get_osfhandle(int fd) { _initfd(); return (fd >= 0 && fd < 20) ? _fdh[fd] : INVALID_HANDLE_VALUE; }

int _winerr(void)
{
    DWORD e = GetLastError();
    return _doserror(e == 2 ? 2 : e == 3 ? 3 : e == 4 ? 4 : e == 5 ? 5 : e == 6 ? 6 : e == 80 || e == 183 ? 5 : 1);
}

static int _newfd(HANDLE h)
{
    int i;
    _initfd();
    for (i = 5; i < 20; i++) if (!_fdh[i]) { _fdh[i] = h; return i; }
    CloseHandle(h);
    errno = EMFILE;
    return -1;
}

int _close(int handle)
{
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (handle > 4) CloseHandle(_fdh[handle]);
    _fdh[handle] = 0;
    _openfd[handle] = 0;
    return 0;
}

int close(int handle) { return _close(handle); }

int _read(int handle, void *buf, unsigned len)
{
    DWORD n = 0;
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (!ReadFile(_fdh[handle], buf, len, &n, 0)) {
        if (GetLastError() == 109) return 0;        /* broken pipe = end of input */
        return _winerr();
    }
    return (int)n;
}

int _write(int handle, void *buf, unsigned len)
{
    DWORD n = 0;
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (len == 0) { if (handle > 4) SetEndOfFile(_fdh[handle]); return 0; }
    if (!WriteFile(_fdh[handle], buf, len, &n, 0)) return _winerr();
    return (int)n;
}

long lseek(int handle, long offset, int fromwhere)
{
    DWORD r;
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1L; }
    r = SetFilePointer(_fdh[handle], offset, 0, fromwhere);
    if (r == 0xFFFFFFFFUL) { _winerr(); return -1L; }
    return (long)r;
}

long tell(int handle) { return lseek(handle, 0L, 1); }

int _open(const char *path, int oflags)
{
    HANDLE h;
    DWORD acc = (oflags & 3) == 0 ? GENERIC_READ : (oflags & 3) == 1 ? GENERIC_WRITE : (GENERIC_READ | GENERIC_WRITE);
    h = CreateFileA(path, acc, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return _winerr();
    return _newfd(h);
}

int _creat(const char *path, int attrib)
{
    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, CREATE_ALWAYS,
                           (attrib & 1) ? FILE_ATTRIBUTE_READONLY : FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return _winerr();
    return _newfd(h);
}

int isatty(int handle)
{
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) return 0;
    return GetFileType(_fdh[handle]) == FILE_TYPE_CHAR;
}

int unlink(const char *path) { if (!DeleteFileA(path)) return _winerr(); return 0; }
int rename(const char *oldname, const char *newname) { if (!MoveFileA(oldname, newname)) return _winerr(); return 0; }

int access(const char *path, int amode)
{
    DWORD a = GetFileAttributesA(path);
    if (a == INVALID_FILE_ATTRIBUTES) return _winerr();
    if ((amode & 2) && (a & FILE_ATTRIBUTE_READONLY)) { errno = EACCES; return -1; }
    return 0;
}

int dup(int handle)
{
    HANDLE h;
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (!DuplicateHandle(GetCurrentProcess(), _fdh[handle], GetCurrentProcess(), &h, 0, 0, 2)) return _winerr();
    handle = _newfd(h);
    return handle;
}

int dup2(int oldhandle, int newhandle)
{
    HANDLE h;
    _initfd();
    if (oldhandle < 0 || oldhandle >= 20 || !_fdh[oldhandle] || newhandle < 0 || newhandle >= 20) { errno = EBADF; return -1; }
    if (!DuplicateHandle(GetCurrentProcess(), _fdh[oldhandle], GetCurrentProcess(), &h, 0, 0, 2)) return _winerr();
    if (_fdh[newhandle] && newhandle > 4) CloseHandle(_fdh[newhandle]);
    _fdh[newhandle] = h;
    _openfd[newhandle] = _openfd[oldhandle];
    return 0;
}
#else
int _close(int handle)
{
    unsigned r, cf;
    _BX = handle;
    _AH = 0x3E;
    __int__(0x21);
    r = _AX;
    cf = _FLAGS & 1;
    if (cf) return _doserror(r);
    if (handle >= 0 && handle < 20) _openfd[handle] = 0;
    return 0;
}

int close(int handle) { return _close(handle); }

int _read(int handle, void *buf, unsigned len)
{
    unsigned r, f;
    asm push ds
    LOADDS(dx, buf);
    asm mov cx, len
    asm mov bx, handle
    asm mov ah, 3Fh
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    return r;
}

int _write(int handle, void *buf, unsigned len)
{
    unsigned r, f;
    asm push ds
    LOADDS(dx, buf);
    asm mov cx, len
    asm mov bx, handle
    asm mov ah, 40h
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    return r;
}

long lseek(int handle, long offset, int fromwhere)
{
    unsigned hi = (unsigned)(offset >> 16), lo = (unsigned)offset, rax, rdx, cf;
    _CX = hi;
    _DX = lo;
    _BX = handle;
    _AL = fromwhere;
    _AH = 0x42;
    __int__(0x21);
    rdx = _DX;
    rax = _AX;
    cf = _FLAGS & 1;
    if (cf) { _doserror(rax); return -1L; }
    return ((long)rdx << 16) | rax;
}

long tell(int handle) { return lseek(handle, 0L, 1); }

int _open(const char *path, int oflags)
{
    unsigned r, f, mode = oflags & 0xF3;
    asm push ds
    LOADDS(dx, path);
    asm mov ax, mode
    asm mov ah, 3Dh
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    return r;
}

int _creat(const char *path, int attrib)
{
    unsigned r, f;
    asm push ds
    LOADDS(dx, path);
    asm mov cx, attrib
    asm mov ah, 3Ch
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    return r;
}

int isatty(int handle)
{
    unsigned r, cf;
    _BX = handle;
    _AX = 0x4400;
    __int__(0x21);
    r = _DX;
    cf = _FLAGS & 1;
    if (cf) return 0;
    return (r & 0x80) != 0;
}

#endif /* primitives */

int open(const char *path, int access, ...)
{
    int h, mode = 0, dosmode;
    if (!(access & (O_TEXT | O_BINARY))) access |= _fmode;
    dosmode = (access & O_RDWR) ? 2 : (access & O_WRONLY) ? 1 : 0;
    if (access & O_CREAT) {
        h = _open(path, dosmode);
        if (h >= 0 && (access & O_EXCL)) { _close(h); errno = EEXIST; return -1; }
        if (h < 0 || (access & O_TRUNC)) {
            if (h >= 0) _close(h);
            h = _creat(path, 0);
            if (h >= 0 && dosmode == 0) { _close(h); h = _open(path, 0); }
        }
    } else {
        h = _open(path, dosmode);
        if (h >= 0 && (access & O_TRUNC)) { _close(h); h = _creat(path, 0); }
    }
    (void)mode;
    if (h < 0) return -1;
    if (isatty(h)) access |= O_DEVICE;
    if (h < 20) _openfd[h] = access;
    if (access & O_APPEND) lseek(h, 0L, 2);
    return h;
}

int creat(const char *path, int amode)
{
    int h = _creat(path, (amode & 0x80) ? 0 : 1);
    if (h >= 0 && h < 20) _openfd[h] = O_RDWR | _fmode;
    return h;
}

int read(int handle, void *buf, unsigned len)
{
    int n, i, j;
    char *p = (char *)buf;
    if (handle < 0 || handle >= 20 || !(_openfd[handle] & O_TEXT)) return _read(handle, buf, len);
    for (;;) {
        n = _read(handle, buf, len);
        if (n <= 0) return n;
        for (i = j = 0; i < n; i++) {
            if (p[i] == 0x1A) { lseek(handle, (long)(i - n), 1); break; }
            if (p[i] != '\r') p[j++] = p[i];
        }
        if (j > 0 || i < n) return j;
    }
}

int write(int handle, void *buf, unsigned len)
{
    char tmp[128];
    char *p = (char *)buf;
    unsigned i, k = 0;
    int r;
    if (handle < 0 || handle >= 20 || !(_openfd[handle] & O_TEXT)) return _write(handle, buf, len);
    for (i = 0; i < len; i++) {
        if (p[i] == '\n') tmp[k++] = '\r';
        tmp[k++] = p[i];
        if (k >= 126) { if (_write(handle, tmp, k) < 0) return -1; k = 0; }
    }
    if (k) { r = _write(handle, tmp, k); if (r < 0) return -1; }
    return len;
}

#if !defined(__WIN64__)
int unlink(const char *path)
{
    unsigned r, f;
    asm push ds
    LOADDS(dx, path);
    asm mov ah, 41h
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    return 0;
}

int rename(const char *oldname, const char *newname)
{
    unsigned r, f;
    asm push ds
    LOADES(di, newname);
    LOADDS(dx, oldname);
    asm mov ah, 56h
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    return 0;
}

int access(const char *path, int amode)
{
    unsigned r, attr, f;
    asm push ds
    LOADDS(dx, path);
    asm mov ax, 4300h
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm mov attr, cx
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    if ((amode & 2) && (attr & 1)) { errno = EACCES; return -1; }
    return 0;
}

#endif

long filelength(int handle)
{
    long cur = lseek(handle, 0L, 1), len;
    if (cur < 0) return -1L;
    len = lseek(handle, 0L, 2);
    lseek(handle, cur, 0);
    return len;
}

int eof(int handle)
{
    long cur = lseek(handle, 0L, 1);
    long len = filelength(handle);
    if (cur < 0 || len < 0) return -1;
    return cur >= len;
}

int setmode(int handle, int amode)
{
    unsigned old;
    if (handle < 0 || handle >= 20) { errno = EBADF; return -1; }
    old = _openfd[handle];
    _openfd[handle] = (old & ~(O_TEXT | O_BINARY)) | (amode & (O_TEXT | O_BINARY));
    return old & (O_TEXT | O_BINARY);
}

#if !defined(__WIN64__)
int dup(int handle)
{
    unsigned r, cf;
    _BX = handle;
    _AH = 0x45;
    __int__(0x21);
    r = _AX;
    cf = _FLAGS & 1;
    if (cf) return _doserror(r);
    if (r < 20 && handle < 20) _openfd[r] = _openfd[handle];
    return r;
}

int dup2(int oldhandle, int newhandle)
{
    unsigned r, cf;
    _CX = newhandle;
    _BX = oldhandle;
    _AH = 0x46;
    __int__(0x21);
    r = _AX;
    cf = _FLAGS & 1;
    if (cf) return _doserror(r);
    if (newhandle < 20 && oldhandle < 20) _openfd[newhandle] = _openfd[oldhandle];
    return 0;
}

#endif

int chsize(int handle, long size)
{
    long cur = lseek(handle, 0L, 1);
    if (lseek(handle, size, 0) < 0) return -1;
    if (_write(handle, (void *)0, 0) < 0) return -1;
    lseek(handle, cur, 0);
    return 0;
}

/* ---------------------------------------------------------------- file times, attributes, locking */
static unsigned _umaskval;
unsigned umask(unsigned mode) { unsigned o = _umaskval; _umaskval = mode; return o; }

#if defined(__WIN64__)
BOOL GetFileTime(HANDLE h, FILETIME *c, FILETIME *a, FILETIME *w);
BOOL SetFileTime(HANDLE h, const FILETIME *c, const FILETIME *a, const FILETIME *w);
BOOL DosDateTimeToFileTime(WORD date, WORD time, FILETIME *ft);
BOOL LocalFileTimeToFileTime(const FILETIME *lft, FILETIME *ft);
BOOL LockFile(HANDLE h, DWORD offLow, DWORD offHigh, DWORD lenLow, DWORD lenHigh);
BOOL UnlockFile(HANDLE h, DWORD offLow, DWORD offHigh, DWORD lenLow, DWORD lenHigh);
BOOL SetFileAttributesA(const char *name, DWORD attr);
DWORD GetTempPathA(DWORD n, char *buf);

int getftime(int handle, struct ftime *ftimep)
{
    FILETIME w, l;
    WORD d, t;
    unsigned short *p = (unsigned short *)ftimep;
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (!GetFileTime(_fdh[handle], 0, 0, &w) || !FileTimeToLocalFileTime(&w, &l) || !FileTimeToDosDateTime(&l, &d, &t)) return _winerr();
    p[0] = t;
    p[1] = d;
    return 0;
}

int setftime(int handle, struct ftime *ftimep)
{
    FILETIME w, l;
    unsigned short *p = (unsigned short *)ftimep;
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (!DosDateTimeToFileTime(p[1], p[0], &l) || !LocalFileTimeToFileTime(&l, &w) || !SetFileTime(_fdh[handle], 0, 0, &w)) return _winerr();
    return 0;
}

int _chmod(const char *path, int func, ...)
{
    DWORD a = GetFileAttributesA(path);
    if (a == INVALID_FILE_ATTRIBUTES) return _winerr();
    if (func) {
        int attrib;
        va_list v;
        va_start(v, func);
        attrib = va_arg(v, int);
        va_end(v);
        if (!SetFileAttributesA(path, (DWORD)(attrib & 0x27) ? (DWORD)(attrib & 0x27) : 0x80)) return _winerr();
        return attrib & 0x27;
    }
    return (int)(a & 0x37);
}

int lock(int handle, long offset, long length)
{
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (!LockFile(_fdh[handle], (DWORD)offset, 0, (DWORD)length, 0)) { errno = EACCES; return -1; }
    return 0;
}

int unlock(int handle, long offset, long length)
{
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (!UnlockFile(_fdh[handle], (DWORD)offset, 0, (DWORD)length, 0)) { errno = EACCES; return -1; }
    return 0;
}

int ioctl(int handle, int func, ...)
{
    _initfd();
    if (handle < 0 || handle >= 20 || !_fdh[handle]) { errno = EBADF; return -1; }
    if (func == 0) return isatty(handle) ? 0x80D3 : 0x0002;
    if (func == 6 || func == 7) return 0xFF;            /* input/output status: ready */
    errno = EINVAL;
    return -1;
}

int creatnew(const char *path, int attrib)
{
    if (access(path, 0) == 0) { errno = EEXIST; return -1; }
    return creat(path, (attrib & 1) ? 0 : 0x80);
}

#else

int getftime(int handle, struct ftime *ftimep)
{
    unsigned r, cx, dx, cf;
    unsigned short *p = (unsigned short *)ftimep;
    _BX = handle;
    _AX = 0x5700;
    __int__(0x21);
    cf = _FLAGS & 1;
    r = _AX; cx = _CX; dx = _DX;
    if (cf) return _doserror(r);
    p[0] = cx;
    p[1] = dx;
    return 0;
}

int setftime(int handle, struct ftime *ftimep)
{
    unsigned r, cf;
    unsigned short *p = (unsigned short *)ftimep;
    unsigned t = p[0], d = p[1];
    _DX = d;
    _CX = t;
    _BX = handle;
    _AX = 0x5701;
    __int__(0x21);
    cf = _FLAGS & 1;
    r = _AX;
    if (cf) return _doserror(r);
    return 0;
}

int _chmod(const char *path, int func, ...)
{
    unsigned r, f, attr = 0, fn = func ? 0x4301 : 0x4300;
    if (func) {
        va_list v;
        va_start(v, func);
        attr = va_arg(v, int);
        va_end(v);
    }
    asm push ds
    LOADDS(dx, path);
    asm mov cx, attr
    asm mov ax, fn
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm mov attr, cx
    asm pushf
    asm pop f
    if (f & 1) return _doserror(r);
    return attr;
}

static int _lockop(int handle, long offset, long length, int op)
{
    unsigned r, cf;
    unsigned ll = (unsigned)length, lh = (unsigned)(length >> 16);
    unsigned ol = (unsigned)offset, oh = (unsigned)(offset >> 16), fn = 0x5C00 | op;
    asm push si
    asm push di
    asm mov di, ll
    asm mov si, lh
    asm mov dx, ol
    asm mov cx, oh
    asm mov bx, handle
    asm mov ax, fn
    asm int 21h
    asm pop di
    asm pop si
    asm mov r, ax
    asm sbb cx, cx
    asm mov cf, cx
    if (cf) return _doserror(r);
    return 0;
}
int lock(int handle, long offset, long length) { return _lockop(handle, offset, length, 0); }
int unlock(int handle, long offset, long length) { return _lockop(handle, offset, length, 1); }

int ioctl(int handle, int func, ...)
{
    unsigned r, cf, vdx = 0, vcx = 0;
    void far *buf = 0;
    va_list v;
    va_start(v, func);
    if (func == 1) vdx = va_arg(v, int);
    else if (func == 2 || func == 3 || func == 4 || func == 5) {
        buf = (void far *)va_arg(v, void *);
        vcx = va_arg(v, int);
    }
    va_end(v);
    if (buf) {
        unsigned bs = FP_SEG(buf), bo = FP_OFF(buf), fn = 0x4400 | (func & 0xFF);
        asm push ds
        asm mov cx, vcx
        asm mov bx, handle
        asm mov ax, bs
        asm mov dx, bo
        asm mov ds, ax
        asm mov ax, fn
        asm int 21h
        asm pop ds
        asm mov r, ax
        asm sbb cx, cx
        asm mov cf, cx
        if (cf) return _doserror(r);
        return r;
    }
    _CX = vcx;
    _DX = vdx;
    _BX = handle;
    _AX = 0x4400 | (func & 0xFF);
    __int__(0x21);
    cf = _FLAGS & 1;
    r = _AX;
    vdx = _DX;
    if (cf) return _doserror(r);
    return func == 0 ? (int)vdx : (int)r;
}

static int _creatx(const char *path, int attrib, int fn)
{
    unsigned r, f;
    asm push ds
    LOADDS(dx, path);
    asm mov cx, attrib
    asm mov ah, byte ptr fn
    asm int 21h
    asm pop ds
    asm mov r, ax
    asm pushf
    asm pop f
    if (f & 1) { if (r == 80) { _doserrno = r; errno = EEXIST; return -1; } return _doserror(r); }
    if (r < 20) _openfd[r] = O_RDWR | _fmode;
    return r;
}
int creatnew(const char *path, int attrib) { return _creatx(path, attrib, 0x5B); }

#endif

int chmod(const char *path, int amode)
{
    int a = _chmod(path, 0);
    if (a == -1) return -1;
    a = (amode & 0x80) ? (a & ~1) : (a | 1);         /* S_IWRITE clears the read-only bit */
    return _chmod(path, 1, a & 0x27) == -1 ? -1 : 0;
}

/* creattemp: path is a directory ending in '\'; a unique name is appended */
int creattemp(char *path, int attrib)
{
    static unsigned long seq;
    unsigned n = 0;
    int i, h;
    while (path[n]) n++;
    for (i = 0; i < 1000; i++) {
        unsigned long v = ((unsigned long)i * 7919UL + ++seq * 104729UL) % 100000000UL;
        int k;
        char *p = path + n;
        for (k = 7; k >= 0; k--) { p[k] = (char)('0' + v % 10); v /= 10; }
        p[8] = '.'; p[9] = '$'; p[10] = '$'; p[11] = '$'; p[12] = 0;
        h = creatnew(path, attrib);
        if (h >= 0) return h;
        if (errno != EEXIST && errno != EACCES) break;
    }
    path[n] = 0;
    return -1;
}
