#ifndef __BIOS_H
#define __BIOS_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
int bioscom(int cmd, char abyte, int port);
int biosdisk(int cmd, int drive, int head, int track, int sector, int nsects, void *buffer);
int biosequip(void);
int bioskey(int cmd);
int biosmemory(void);
int biosprint(int cmd, int abyte, int port);
long biostime(int cmd, long newtime);
#ifdef __cplusplus
}
#endif
#endif
