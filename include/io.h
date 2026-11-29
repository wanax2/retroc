/* io.h - RetroC (Turbo C compatible) */
#ifndef __IO_H
#define __IO_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
struct ftime { unsigned ft_tsec : 5; unsigned ft_min : 6; unsigned ft_hour : 5; unsigned ft_day : 5; unsigned ft_month : 4; unsigned ft_year : 7; };
#define SEEK_CUR 1
#define SEEK_END 2
#define SEEK_SET 0
int access(const char *path, int amode);
int chmod(const char *path, int amode);
int _chmod(const char *path, int func, ...);
int chsize(int handle, long size);
int close(int handle);
int _close(int handle);
int creat(const char *path, int amode);
int _creat(const char *path, int attrib);
int creatnew(const char *path, int mode);
int creattemp(char *path, int attrib);
int dup(int handle);
int dup2(int oldhandle, int newhandle);
int eof(int handle);
long filelength(int handle);
int getftime(int handle, struct ftime *ftimep);
int ioctl(int handle, int func, ...);
int isatty(int handle);
int lock(int handle, long offset, long length);
long lseek(int handle, long offset, int fromwhere);
int open(const char *path, int access, ...);
int _open(const char *filename, int oflags);
int read(int handle, void *buf, unsigned len);
int _read(int handle, void *buf, unsigned len);
int setftime(int handle, struct ftime *ftimep);
int setmode(int handle, int amode);
long tell(int handle);
unsigned umask(unsigned mode);
int unlink(const char *path);
int unlock(int handle, long offset, long length);
int write(int handle, void *buf, unsigned len);
int _write(int handle, void *buf, unsigned len);
#ifdef __cplusplus
}
#endif
#endif
