#ifndef __PROCESS_H
#define __PROCESS_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#define P_WAIT 0
#define P_NOWAIT 1
#define P_OVERLAY 2
void abort(void);
void exit(int status);
void _exit(int status);
int system(const char *command);
int spawnl(int mode, char *path, char *arg0, ...);
int spawnle(int mode, char *path, char *arg0, ...);
int spawnlp(int mode, char *path, char *arg0, ...);
int spawnlpe(int mode, char *path, char *arg0, ...);
int spawnv(int mode, char *path, char *argv[]);
int spawnve(int mode, char *path, char *argv[], char *envp[]);
int spawnvp(int mode, char *path, char *argv[]);
int spawnvpe(int mode, char *path, char *argv[], char *envp[]);
int execl(char *path, char *arg0, ...);
int execle(char *path, char *arg0, ...);
int execlp(char *path, char *arg0, ...);
int execlpe(char *path, char *arg0, ...);
int execv(char *path, char *argv[]);
int execve(char *path, char *argv[], char *envp[]);
int execvp(char *path, char *argv[]);
int execvpe(char *path, char *argv[], char *envp[]);
extern unsigned _psp;
#define getpid() (_psp)
#ifdef __cplusplus
}
#endif
#endif
