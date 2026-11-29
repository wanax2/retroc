#ifndef __DIR_H
#define __DIR_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#define WILDCARDS 0x01
#define EXTENSION 0x02
#define FILENAME 0x04
#define DIRECTORY 0x08
#define DRIVE 0x10
#define MAXPATH 80
#define MAXDRIVE 3
#define MAXDIR 66
#define MAXFILE 9
#define MAXEXT 5
#ifndef _FFBLK_DEF
#define _FFBLK_DEF
struct ffblk { char ff_reserved[21]; char ff_attrib; unsigned short ff_ftime; unsigned short ff_fdate; long ff_fsize; char ff_name[13]; };
#endif
int chdir(const char *path);
int findfirst(const char *pathname, struct ffblk *ffblk, int attrib);
int findnext(struct ffblk *ffblk);
void fnmerge(char *path, const char *drive, const char *dir, const char *name, const char *ext);
int fnsplit(const char *path, char *drive, char *dir, char *name, char *ext);
int getcurdir(int drive, char *directory);
char *getcwd(char *buf, int buflen);
int getdisk(void);
int mkdir(const char *path);
char *mktemp(char *templat);
int rmdir(const char *path);
char *searchpath(const char *file);
int setdisk(int drive);
#ifdef __cplusplus
}
#endif
#endif
