#ifndef __STAT_H
#define __STAT_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#define S_IFMT 0xF000
#define S_IFREG 0x8000
#define S_IFDIR 0x4000
#define S_IFCHR 0x2000
#define S_IREAD 0x0100
#define S_IWRITE 0x0080
#define S_IEXEC 0x0040
struct stat { short st_dev; short st_ino; short st_mode; short st_nlink; int st_uid; int st_gid; short st_rdev; long st_size; long st_atime; long st_mtime; long st_ctime; };
int fstat(int handle, struct stat *statbuf);
int stat(char *path, struct stat *statbuf);
#ifdef __cplusplus
}
#endif
#endif
