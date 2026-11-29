#ifndef __SIGNAL_H
#define __SIGNAL_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int sig_atomic_t;
typedef void (*_sighandler)(int);
#define SIG_DFL ((_sighandler)0)
#define SIG_IGN ((_sighandler)1)
#define SIG_ERR ((_sighandler)-1)
#define SIGINT 2
#define SIGILL 4
#define SIGFPE 8
#define SIGSEGV 11
#define SIGTERM 15
#define SIGABRT 22
int raise(int sig);
_sighandler signal(int sig, _sighandler func);
#ifdef __cplusplus
}
#endif
#endif
