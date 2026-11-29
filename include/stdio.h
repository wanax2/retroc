/* stdio.h - RetroC (Turbo C compatible) */
#ifndef __STDIO_H
#define __STDIO_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef _SIZE_T
#define _SIZE_T
typedef __SIZE_TYPE__ size_t;
#endif
#ifndef NULL
#if defined(__WIN64__)
#define NULL 0LL
#elif defined(__TINY__) || defined(__SMALL__) || defined(__MEDIUM__)
#define NULL 0
#else
#define NULL 0L
#endif
#endif
typedef long fpos_t;

typedef struct {
    short level;              /* chars left in buffer (read) / free (write) */
    unsigned flags;
    char fd;
    unsigned char hold;       /* ungetc char when unbuffered */
    short bsize;
    unsigned char *buffer;
    unsigned char *curp;
    unsigned istemp;
    short token;
} FILE;

#define _F_RDWR 0x0003
#define _F_READ 0x0001
#define _F_WRIT 0x0002
#define _F_BUF  0x0004
#define _F_LBUF 0x0008
#define _F_ERR  0x0010
#define _F_EOF  0x0020
#define _F_BIN  0x0040
#define _F_IN   0x0080
#define _F_OUT  0x0100
#define _F_TERM 0x0200
#define _F_UNGT 0x0400

#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2

#define BUFSIZ 512
#define EOF (-1)
#define FOPEN_MAX 20
#define SYS_OPEN 20
#define FILENAME_MAX 80
#define L_ctermid 5
#define L_tmpnam 13
#define TMP_MAX 0xFFFF
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

extern FILE _streams[];
#define stdin  (&_streams[0])
#define stdout (&_streams[1])
#define stderr (&_streams[2])
#define stdaux (&_streams[3])
#define stdprn (&_streams[4])

void clearerr(FILE *fp);
int fclose(FILE *fp);
int fcloseall(void);
FILE *fdopen(int handle, char *type);
int fflush(FILE *fp);
int flushall(void);
int fgetc(FILE *fp);
int fgetchar(void);
int fgetpos(FILE *fp, fpos_t *pos);
char *fgets(char *s, int n, FILE *fp);
FILE *fopen(const char *path, const char *mode);
int fprintf(FILE *fp, const char *format, ...);
int fputc(int c, FILE *fp);
int fputchar(int c);
int fputs(const char *s, FILE *fp);
size_t fread(void *ptr, size_t size, size_t n, FILE *fp);
FILE *freopen(const char *path, const char *mode, FILE *fp);
int fscanf(FILE *fp, const char *format, ...);
int fseek(FILE *fp, long offset, int whence);
int fsetpos(FILE *fp, const fpos_t *pos);
long ftell(FILE *fp);
size_t fwrite(const void *ptr, size_t size, size_t n, FILE *fp);
char *gets(char *s);
int getw(FILE *fp);
void perror(const char *s);
int printf(const char *format, ...);
int puts(const char *s);
int putw(int w, FILE *fp);
int remove(const char *path);
int rename(const char *oldname, const char *newname);
void rewind(FILE *fp);
int scanf(const char *format, ...);
void setbuf(FILE *fp, char *buf);
int setvbuf(FILE *fp, char *buf, int type, size_t size);
int sprintf(char *buffer, const char *format, ...);
int sscanf(const char *buffer, const char *format, ...);
char *strerror(int errnum);
char *_strerror(const char *s);
FILE *tmpfile(void);
char *tmpnam(char *s);
int ungetc(int c, FILE *fp);
int unlink(const char *path);
int vfprintf(FILE *fp, const char *format, void *arglist);
int vfscanf(FILE *fp, const char *format, void *arglist);
int vprintf(const char *format, void *arglist);
int vscanf(const char *format, void *arglist);
int vsprintf(char *buffer, const char *format, void *arglist);
int vsscanf(const char *buffer, const char *format, void *arglist);
int _fgetc(FILE *fp);
int _fputc(int c, FILE *fp);

#define ferror(f) ((f)->flags & _F_ERR)
#define feof(f) ((f)->flags & _F_EOF)
#define fileno(f) ((f)->fd)
#define remove(path) unlink(path)
#define getc(f) fgetc(f)
#define putc(c, f) fputc((c), f)
#define getchar() fgetc(stdin)
#define putchar(c) fputc((c), stdout)
#ifdef __cplusplus
}
#endif
#endif
