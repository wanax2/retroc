/* except.h - RetroC (Borland C++ 4.x compatible exception support) */
#ifndef __EXCEPT_H
#define __EXCEPT_H
#include <_defs.h>
#include <typeinfo.h>

typedef void (*terminate_function)();
typedef void (*unexpected_function)();
terminate_function set_terminate(terminate_function f);
unexpected_function set_unexpected(unexpected_function f);
void terminate();
void unexpected();

class xmsg {
public:
    xmsg(const char *msg);
    xmsg(const xmsg &o);
    virtual ~xmsg();
    xmsg &operator=(const xmsg &o);
    const char *why() const { return str; }
    void raise();
private:
    char *str;
};
class xalloc : public xmsg {
public:
    xalloc(const char *msg, unsigned size) : xmsg(msg), siz(size) {}
    unsigned requested() const { return siz; }
    void raise();
private:
    unsigned siz;
};
extern char *__throwExceptionName;
extern char *__throwFileName;
extern unsigned __throwLineNumber;
#endif
