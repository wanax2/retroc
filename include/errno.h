#ifndef __ERRNO_H
#define __ERRNO_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#define EZERO 0
#define EINVFNC 1
#define ENOFILE 2
#define ENOENT 2
#define ENOPATH 3
#define EMFILE 4
#define EACCES 5
#define EBADF 6
#define ECONTR 7
#define ENOMEM 8
#define EINVMEM 9
#define EINVENV 10
#define EINVFMT 11
#define EINVACC 12
#define EINVDAT 13
#define EINVDRV 15
#define ECURDIR 16
#define ENOTSAM 17
#define ENMFILE 18
#define EINVAL 19
#define E2BIG 20
#define ENOEXEC 21
#define EXDEV 22
#define EDOM 33
#define ERANGE 34
#define EEXIST 35
extern int errno;
extern int _doserrno;
extern char *sys_errlist[];
extern int sys_nerr;
#ifdef __cplusplus
}
#endif
#endif
