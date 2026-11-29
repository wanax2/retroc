/* stdio.c - buffered stream I/O */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <fcntl.h>
#include <errno.h>

#undef getc
#undef putc
#undef getchar
#undef putchar
#undef remove

extern unsigned _openfd[];

FILE _streams[FOPEN_MAX] = {
    { 0, _F_READ, 0, 0, 0, NULL, NULL, 0, 0 },
    { 0, _F_WRIT, 1, 0, 0, NULL, NULL, 0, 0 },
    { 0, _F_WRIT, 2, 0, 0, NULL, NULL, 0, 0 },
    { 0, _F_RDWR | _F_BIN, 3, 0, 0, NULL, NULL, 0, 0 },
    { 0, _F_WRIT | _F_BIN, 4, 0, 0, NULL, NULL, 0, 0 }
};

static unsigned char _stdinbuf[BUFSIZ];
static unsigned char _stdoutbuf[BUFSIZ];

void _setupio(void)
{
    int i;
    for (i = 0; i < 5; i++) {
        if (isatty(_streams[i].fd)) _streams[i].flags |= _F_TERM;
    }
    stdin->buffer = _stdinbuf;
    stdin->bsize = BUFSIZ;
    stdin->flags |= _F_BUF;
    stdout->buffer = _stdoutbuf;
    stdout->bsize = BUFSIZ;
    stdout->flags |= _F_BUF;
    if (stdout->flags & _F_TERM) stdout->flags |= _F_LBUF;
    stdout->curp = stdout->buffer;
    stdin->curp = stdin->buffer;
}

static int _flushout(FILE *fp)
{
    int n = fp->level;
    fp->level = 0;
    fp->curp = fp->buffer;
    if (n > 0 && _write(fp->fd, fp->buffer, n) != n) {
        fp->flags |= _F_ERR;
        return EOF;
    }
    return 0;
}

int fflush(FILE *fp)
{
    if (fp == NULL) return flushall();
    if (fp->flags & _F_OUT) return _flushout(fp);
    if (fp->flags & _F_IN) {
        /* discard read buffer, reposition file to logical position */
        if (fp->level > 0 && !(fp->flags & _F_TERM)) lseek(fp->fd, -(long)fp->level, SEEK_CUR);
        fp->level = 0;
        fp->curp = fp->buffer;
        fp->flags &= ~(_F_IN | _F_UNGT);
    }
    return 0;
}

int flushall(void)
{
    int i, n = 0;
    for (i = 0; i < FOPEN_MAX; i++)
        if (_streams[i].flags & _F_RDWR) { fflush(&_streams[i]); n++; }
    return n;
}

void _cleanup(void)
{
    int i;
    for (i = 0; i < FOPEN_MAX; i++)
        if (_streams[i].flags & _F_RDWR) {
            fflush(&_streams[i]);
            if (_streams[i].istemp) { fclose(&_streams[i]); }
        }
}

static int _getbuf(FILE *fp)
{
    if (fp->buffer || fp->bsize < 0) return 0;
    fp->buffer = (unsigned char *)malloc(BUFSIZ);
    if (!fp->buffer) { fp->bsize = -1; return -1; }
    fp->bsize = BUFSIZ;
    fp->flags |= _F_BUF;
    fp->curp = fp->buffer;
    return 0;
}

int _fgetc(FILE *fp)
{
    unsigned char c;
    int n;
    if (fp->flags & _F_UNGT) {
        fp->flags &= ~_F_UNGT;
        return fp->hold;
    }
    if (!(fp->flags & _F_READ)) { fp->flags |= _F_ERR; return EOF; }
    if (fp->flags & _F_OUT) { _flushout(fp); fp->flags &= ~_F_OUT; }
    fp->flags |= _F_IN;
    for (;;) {
        if (fp->level <= 0) {
            if (fp->flags & _F_EOF) return EOF;
            if (fp->flags & _F_TERM) fflush(stdout);
            _getbuf(fp);
            if (fp->bsize > 0) {
                n = _read(fp->fd, fp->buffer, fp->bsize);
                if (n <= 0) { fp->flags |= (n < 0 ? _F_ERR : _F_EOF); fp->level = 0; return EOF; }
                fp->level = n;
                fp->curp = fp->buffer;
            } else {
                n = _read(fp->fd, &c, 1);
                if (n <= 0) { fp->flags |= (n < 0 ? _F_ERR : _F_EOF); return EOF; }
                if (!(fp->flags & _F_BIN)) {
                    if (c == '\r') continue;
                    if (c == 0x1A) { fp->flags |= _F_EOF; return EOF; }
                }
                return c;
            }
        }
        c = *fp->curp++;
        fp->level--;
        if (!(fp->flags & _F_BIN)) {
            if (c == '\r') continue;
            if (c == 0x1A) { fp->flags |= _F_EOF; fp->level = 0; return EOF; }
        }
        return c;
    }
}

int fgetc(FILE *fp) { return _fgetc(fp); }
int fgetchar(void) { return _fgetc(stdin); }

int _fputc(int ch, FILE *fp)
{
    unsigned char c = (unsigned char)ch;
    if (!(fp->flags & _F_WRIT)) { fp->flags |= _F_ERR; return EOF; }
    if (fp->flags & _F_IN) fflush(fp);
    fp->flags |= _F_OUT;
    if (c == '\n' && !(fp->flags & _F_BIN)) {
        if (_fputc('\r', fp) == EOF) return EOF;
    }
    if (fp->buffer == NULL && fp != stderr) _getbuf(fp);
    if (fp->buffer == NULL || fp->bsize <= 0) {
        if (_write(fp->fd, &c, 1) != 1) { fp->flags |= _F_ERR; return EOF; }
        return c;
    }
    if (fp->level == 0) fp->curp = fp->buffer;
    *fp->curp++ = c;
    fp->level++;
    if (fp->level >= fp->bsize || ((fp->flags & _F_LBUF) && c == '\n')) {
        if (_flushout(fp) == EOF) return EOF;
    }
    return c;
}

int fputc(int c, FILE *fp) { return _fputc(c, fp); }
int fputchar(int c) { return _fputc(c, stdout); }
int getc(FILE *fp) { return _fgetc(fp); }
int putc(int c, FILE *fp) { return _fputc(c, fp); }
int getchar(void) { return _fgetc(stdin); }
int putchar(int c) { return _fputc(c, stdout); }

int ungetc(int c, FILE *fp)
{
    if (c == EOF || (fp->flags & _F_UNGT)) return EOF;
    fp->flags |= _F_UNGT;
    fp->flags &= ~_F_EOF;
    fp->hold = (unsigned char)c;
    return c;
}

int fputs(const char *s, FILE *fp)
{
    int c = 0;
    while (*s) c = _fputc(*s++, fp);
    return c == EOF ? EOF : 0;
}

int puts(const char *s)
{
    if (fputs(s, stdout) == EOF) return EOF;
    return _fputc('\n', stdout);
}

char *fgets(char *s, int n, FILE *fp)
{
    char *p = s;
    int c = 0;
    while (--n > 0) {
        c = _fgetc(fp);
        if (c == EOF) break;
        *p++ = (char)c;
        if (c == '\n') break;
    }
    if (p == s && c == EOF) return NULL;
    *p = 0;
    return s;
}

char *gets(char *s)
{
    char *p = s;
    int c;
    for (;;) {
        c = _fgetc(stdin);
        if (c == EOF) { if (p == s) return NULL; break; }
        if (c == '\n') break;
        *p++ = (char)c;
    }
    *p = 0;
    return s;
}

size_t fread(void *ptr, size_t size, size_t n, FILE *fp)
{
    char *p = (char *)ptr;
    size_t i, j;
    int c;
    for (i = 0; i < n; i++) {
        for (j = 0; j < size; j++) {
            c = _fgetc(fp);
            if (c == EOF) return i;
            *p++ = (char)c;
        }
    }
    return n;
}

size_t fwrite(const void *ptr, size_t size, size_t n, FILE *fp)
{
    const char *p = (const char *)ptr;
    size_t i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < size; j++)
            if (_fputc(*p++, fp) == EOF) return i;
    return n;
}

static FILE *_getstream(void)
{
    int i;
    for (i = 5; i < FOPEN_MAX; i++)
        if (!(_streams[i].flags & _F_RDWR)) return &_streams[i];
    errno = EMFILE;
    return NULL;
}

static int _openmode(const char *mode, unsigned *fl)
{
    int oflag;
    char m = *mode++;
    if (m == 'r') { oflag = O_RDONLY; *fl = _F_READ; }
    else if (m == 'w') { oflag = O_WRONLY | O_CREAT | O_TRUNC; *fl = _F_WRIT; }
    else if (m == 'a') { oflag = O_WRONLY | O_CREAT | O_APPEND; *fl = _F_WRIT; }
    else { *fl = 0; return 0; }
    while (*mode) {
        if (*mode == '+') { oflag = (oflag & ~(O_RDONLY | O_WRONLY)) | O_RDWR; *fl = _F_RDWR; }
        else if (*mode == 'b') { oflag |= O_BINARY; *fl |= _F_BIN; }
        else if (*mode == 't') oflag |= O_TEXT;
        mode++;
    }
    if (!(oflag & (O_BINARY | O_TEXT))) {
        extern int _fmode;
        if (_fmode & O_BINARY) { oflag |= O_BINARY; *fl |= _F_BIN; }
    }
    return oflag;
}

static FILE *_openfp(FILE *fp, const char *path, const char *mode)
{
    unsigned fl;
    int oflag = _openmode(mode, &fl), fd;
    if (!fl) { errno = EINVAL; return NULL; }
    fd = open(path, oflag);
    if (fd < 0) return NULL;
    fp->fd = fd;
    fp->flags = fl;
    fp->level = 0;
    fp->buffer = NULL;
    fp->curp = NULL;
    fp->bsize = 0;
    fp->istemp = 0;
    if (isatty(fd)) fp->flags |= _F_TERM;
    return fp;
}

FILE *fopen(const char *path, const char *mode)
{
    FILE *fp = _getstream();
    if (!fp) return NULL;
    return _openfp(fp, path, mode);
}

FILE *freopen(const char *path, const char *mode, FILE *fp)
{
    fclose(fp);
    return _openfp(fp, path, mode);
}

FILE *fdopen(int handle, char *type)
{
    unsigned fl;
    FILE *fp = _getstream();
    if (!fp) return NULL;
    _openmode(type, &fl);
    if (!fl) return NULL;
    fp->fd = handle;
    fp->flags = fl;
    fp->level = 0;
    fp->buffer = NULL;
    fp->bsize = 0;
    if (isatty(handle)) fp->flags |= _F_TERM;
    return fp;
}

int fclose(FILE *fp)
{
    int r = 0;
    if (!(fp->flags & _F_RDWR)) return EOF;
    if (fflush(fp)) r = EOF;
    if (fp->fd > 4 && close(fp->fd)) r = EOF;
    if (fp->buffer && fp->buffer != _stdinbuf && fp->buffer != _stdoutbuf && (fp->flags & _F_BUF)) free(fp->buffer);
    fp->buffer = NULL;
    fp->flags = 0;
    fp->level = 0;
    fp->bsize = 0;
    return r;
}

int fcloseall(void)
{
    int i, n = 0;
    for (i = 5; i < FOPEN_MAX; i++)
        if (_streams[i].flags & _F_RDWR) { fclose(&_streams[i]); n++; }
    return n;
}

int fseek(FILE *fp, long offset, int whence)
{
    if (whence == SEEK_CUR && (fp->flags & _F_IN)) offset -= fp->level + ((fp->flags & _F_UNGT) ? 1 : 0);
    fflush(fp);
    fp->level = 0;
    fp->flags &= ~(_F_EOF | _F_IN | _F_OUT | _F_UNGT);
    return lseek(fp->fd, offset, whence) < 0 ? -1 : 0;
}

long ftell(FILE *fp)
{
    long pos = lseek(fp->fd, 0L, SEEK_CUR);
    if (pos < 0) return -1L;
    if (fp->flags & _F_IN) {
        int i;
        pos -= fp->level;
        /* text mode: CR characters still in the buffer were counted by DOS */
        if (fp->flags & _F_UNGT) pos--;
        (void)i;
    } else if (fp->flags & _F_OUT) pos += fp->level;
    return pos;
}

void rewind(FILE *fp)
{
    fseek(fp, 0L, SEEK_SET);
    fp->flags &= ~_F_ERR;
}

int fgetpos(FILE *fp, fpos_t *pos) { *pos = ftell(fp); return *pos < 0 ? -1 : 0; }
int fsetpos(FILE *fp, const fpos_t *pos) { return fseek(fp, *pos, SEEK_SET); }
void clearerr(FILE *fp) { fp->flags &= ~(_F_ERR | _F_EOF); }

int setvbuf(FILE *fp, char *buf, int type, size_t size)
{
    fflush(fp);
    if (fp->buffer && (fp->flags & _F_BUF) && fp->buffer != _stdinbuf && fp->buffer != _stdoutbuf) free(fp->buffer);
    fp->flags &= ~(_F_BUF | _F_LBUF);
    fp->level = 0;
    if (type == _IONBF) { fp->buffer = NULL; fp->bsize = -1; return 0; }
    if (buf) { fp->buffer = (unsigned char *)buf; fp->bsize = size; }
    else { fp->buffer = (unsigned char *)malloc(size); if (!fp->buffer) return EOF; fp->bsize = size; fp->flags |= _F_BUF; }
    if (type == _IOLBF) fp->flags |= _F_LBUF;
    fp->curp = fp->buffer;
    return 0;
}

void setbuf(FILE *fp, char *buf) { setvbuf(fp, buf, buf ? _IOFBF : _IONBF, BUFSIZ); }

int getw(FILE *fp)
{
    int lo = _fgetc(fp), hi;
    if (lo == EOF) return EOF;
    hi = _fgetc(fp);
    if (hi == EOF) return EOF;
    return (hi << 8) | lo;
}

int putw(int w, FILE *fp)
{
    if (_fputc(w & 0xFF, fp) == EOF || _fputc((w >> 8) & 0xFF, fp) == EOF) return EOF;
    return w;
}

char *sys_errlist[] = {
    "Error 0", "Invalid function number", "No such file or directory", "Path not found",
    "Too many open files", "Permission denied", "Bad file number", "Memory arena trashed",
    "Not enough memory", "Invalid memory block address", "Invalid environment", "Invalid format",
    "Invalid access code", "Invalid data", "", "No such device", "Attempted to remove current directory",
    "Not same device", "No more files", "Invalid argument", "Arg list too big", "Exec format error",
    "Cross-device link", "", "", "", "", "", "", "", "", "", "", "Math argument", "Result too large",
    "File already exists"
};
int sys_nerr = 36;

char *strerror(int errnum)
{
    static char buf[32];
    if (errnum >= 0 && errnum < sys_nerr) return sys_errlist[errnum];
    sprintf(buf, "Unknown error %d", errnum);
    return buf;
}

void perror(const char *s)
{
    if (s && *s) { fputs(s, stderr); fputs(": ", stderr); }
    fputs(strerror(errno), stderr);
    fputs("\n", stderr);
}

char *tmpnam(char *s)
{
    static char buf[L_tmpnam];
    static unsigned n;
    if (!s) s = buf;
    do {
        sprintf(s, "TMP%u.$$$", ++n);
    } while (access(s, 0) == 0);
    return s;
}

FILE *tmpfile(void)
{
    char name[L_tmpnam];
    FILE *fp = fopen(tmpnam(name), "w+b");
    if (fp) fp->istemp = 1;
    return fp;
}

int remove(const char *path) { return unlink(path); }
