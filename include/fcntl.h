#ifndef __FCNTL_H
#define __FCNTL_H
#include <_defs.h>
#define O_RDONLY 1
#define O_WRONLY 2
#define O_RDWR 4
#define O_ACCMODE 7
#define O_CREAT 0x0100
#define O_TRUNC 0x0200
#define O_EXCL 0x0400
#define O_APPEND 0x0800
#define O_CHANGED 0x1000
#define O_DEVICE 0x2000
#define O_TEXT 0x4000
#define O_BINARY 0x8000
#define O_NOINHERIT 0x80
#define O_DENYALL 0x10
#define O_DENYWRITE 0x20
#define O_DENYREAD 0x30
#define O_DENYNONE 0x40
extern int _fmode;
#endif
