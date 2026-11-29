// except.cpp - C++ exception handling and RTTI support (setjmp based)
#include <except.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>

int type_info::operator==(const type_info &o) const { return this == &o || strcmp(__name, o.__name) == 0; }
int type_info::before(const type_info &o) const { return strcmp(__name, o.__name) < 0; }

char *__throwExceptionName = 0;
char *__throwFileName = 0;
unsigned __throwLineNumber = 0;

static void __default_terminate()
{
    _write(2, "Abnormal program termination\r\n", 30);
    _exit(3);
}
static terminate_function __terminate_fn = __default_terminate;
static unexpected_function __unexpected_fn = terminate;
terminate_function set_terminate(terminate_function f) { terminate_function o = __terminate_fn; __terminate_fn = f ? f : __default_terminate; return o; }
unexpected_function set_unexpected(unexpected_function f) { unexpected_function o = __unexpected_fn; __unexpected_fn = f ? f : terminate; return o; }
void terminate() { (*__terminate_fn)(); __default_terminate(); }
void unexpected() { (*__unexpected_fn)(); terminate(); }

xmsg::xmsg(const char *msg) { str = new char[strlen(msg) + 1]; strcpy(str, msg); }
xmsg::xmsg(const xmsg &o) { str = new char[strlen(o.str) + 1]; strcpy(str, o.str); }
xmsg::~xmsg() { delete[] str; }
xmsg &xmsg::operator=(const xmsg &o)
{
    if (this != &o) { delete[] str; str = new char[strlen(o.str) + 1]; strcpy(str, o.str); }
    return *this;
}
void xmsg::raise() { throw *this; }
void xalloc::raise() { throw *this; }

extern "C" {

struct __xnode { struct __xnode *next; void *obj; void (*dtor)(void *, int); };
struct __xframe {
    jmp_buf jb;
    struct __xframe *prev;
    struct __xnode *top;
    void *xobj;
    const type_info *xtype;
    void (*xdtor)(void *, int);
    void *adj;
    void *ptrtmp;
    int handled;
};

static struct __xnode *__xtop;
static struct __xframe *__xframes;
static void *__curobj;                 /* exception being handled (for "throw;") */
static const type_info *__curtype;
static void (*__curdtor)(void *, int);

void __rcc_xpush(void *node, void *obj, void (*dtor)(void *, int))
{
    struct __xnode *n = (struct __xnode *)node;
    n->obj = obj;
    n->dtor = dtor;
    n->next = __xtop;
    __xtop = n;
}
void __rcc_xpop(void *node)
{
    struct __xnode *n = (struct __xnode *)node;
    __xtop = n->next;
}

void __rcc_try_enter(void *frame)
{
    struct __xframe *f = (struct __xframe *)frame;
    f->prev = __xframes;
    f->top = __xtop;
    f->xobj = 0;
    f->handled = 0;
    __xframes = f;
}
int __rcc_try_thrown(void *frame) { return ((struct __xframe *)frame)->xobj != 0; }
void __rcc_try_leave(void *frame)
{
    struct __xframe *f = (struct __xframe *)frame;
    if (__xframes == f) __xframes = f->prev;
}

void *__rcc_xalloc(unsigned long size)
{
    void *p = malloc((size_t)(size ? size : 1));
    if (!p) terminate();
    return p;
}

void __rcc_throw(void *obj, const type_info *t, void (*dtor)(void *, int))
{
    struct __xframe *f = __xframes;
    if (!f) terminate();
    /* destroy the automatic objects of the frames being left */
    while (__xtop && __xtop != f->top) {
        struct __xnode *n = __xtop;
        __xtop = n->next;
        (*n->dtor)(n->obj, 2);
    }
    __xframes = f->prev;
    f->xobj = obj;
    f->xtype = t;
    f->xdtor = dtor;
    longjmp(f->jb, 1);
}

/* no handler of the try block matched: pass the exception on */
void __rcc_rethrow_from(void *frame)
{
    struct __xframe *f = (struct __xframe *)frame;
    __rcc_throw(f->xobj, f->xtype, f->xdtor);
}
void __rcc_rethrow(void)
{
    if (!__curobj) terminate();
    __rcc_throw(__curobj, __curtype, __curdtor);
}

static int __findbase(const type_info *from, const type_info *to, int *off)
{
    int i, found = 0;
    for (i = 0; i < from->__nbases; i++) {
        if (*from->__bases[i].type == *to) {
            if (found && *off != from->__bases[i].offset) return 0;    /* ambiguous */
            *off = from->__bases[i].offset;
            found = 1;
        }
    }
    return found;
}

/* does handler type h (0: catch(...)) accept the exception?  sets the handler's object address */
int __rcc_catch(void *frame, const type_info *h)
{
    struct __xframe *f = (struct __xframe *)frame;
    int off;
    if (!h) { f->adj = f->xobj; goto ok; }
    if (*h == *f->xtype) { f->adj = f->xobj; goto ok; }
    if (h->__kind == 1 && f->xtype->__kind == 1 && __findbase(f->xtype, h, &off)) {
        f->adj = (char *)f->xobj + off;
        goto ok;
    }
    if (h->__kind == 2 && f->xtype->__kind == 2) {
        const type_info *hp = h->__ptr, *tp = f->xtype->__ptr;
        void *pv = *(void **)f->xobj;
        if (hp && tp && (*hp == *tp || strcmp(hp->__name, "void") == 0)) { f->adj = f->xobj; goto ok; }
        if (hp && tp && hp->__kind == 1 && tp->__kind == 1 && __findbase(tp, hp, &off)) {
            f->ptrtmp = pv ? (char *)pv + off : 0;
            f->adj = &f->ptrtmp;
            goto ok;
        }
    }
    return 0;
ok:
    __curobj = f->xobj;
    __curtype = f->xtype;
    __curdtor = f->xdtor;
    f->handled = 1;
    return 1;
}
void *__rcc_catch_adj(void *frame) { return ((struct __xframe *)frame)->adj; }

/* end of a handler: destroy the exception object */
void __rcc_catch_end(void *frame)
{
    struct __xframe *f = (struct __xframe *)frame;
    if (f->xobj) {
        if (f->xdtor) (*f->xdtor)(f->xobj, 2);
        free(f->xobj);
        if (__curobj == f->xobj) __curobj = 0;
        f->xobj = 0;
    }
}

/* dynamic_cast: obj points to a polymorphic subobject whose vptr is at vptroff */
void *__rcc_dyncast(void *obj, int vptroff, const type_info *target, int toVoid)
{
    char *vptr, *complete;
    const type_info *ti;
    int off;
    if (!obj) return 0;
    vptr = *(char **)((char *)obj + vptroff);
    ti = *(const type_info **)(vptr - (int)(sizeof(void *) + sizeof(int)));
    off = *(int *)(vptr - (int)sizeof(int));
    complete = (char *)obj + vptroff - off;
    if (toVoid) return complete;
    if (!ti) return 0;
    if (*ti == *target) return complete;
    if (__findbase(ti, target, &off)) return complete + off;
    return 0;
}
const type_info *__rcc_typeid(void *obj, int vptroff)
{
    char *vptr;
    if (!obj) throw Bad_typeid();
    vptr = *(char **)((char *)obj + vptroff);
    return *(const type_info **)(vptr - (int)(sizeof(void *) + sizeof(int)));
}
void __rcc_bad_cast(void) { throw Bad_cast(); }

}
