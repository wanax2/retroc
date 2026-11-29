// exceptions, RTTI, new-style casts (Borland C++ 4.x)
#include <stdio.h>
#include <string.h>
#include <typeinfo.h>

struct Res {
    char n[16];
    Res(const char *s) { strcpy(n, s); printf("acquire %s\n", n); }
    ~Res() { printf("release %s\n", n); }
};

struct Error {
    int code;
    char msg[32];
    Error(int c, const char *m) : code(c) { strcpy(msg, m); }
    virtual ~Error() {}
    virtual const char *kind() const { return "Error"; }
};
struct IOError : Error {
    IOError(const char *m) : Error(5, m) {}
    const char *kind() const { return "IOError"; }
};

void level3(int what)
{
    Res r("level3");
    if (what == 1) throw 42;
    if (what == 2) throw IOError("disk full");
    if (what == 3) throw "c-string";
    if (what == 4) throw 2.5;
    printf("level3 done\n");
}
void level2(int what)
{
    Res r("level2");
    level3(what);
    printf("level2 done\n");
}
int level1(int what)
{
    try {
        level2(what);
    } catch (int i) {
        printf("caught int %d\n", i);
        return 1;
    } catch (Error &e) {
        printf("caught %s code %d: %s\n", e.kind(), e.code, e.msg);
        return 2;
    } catch (const char *s) {
        printf("caught string %s\n", s);
        return 3;
    }
    return 0;
}

struct Animal { virtual ~Animal() {} virtual const char *sound() { return "..."; } };
struct Dog : Animal { const char *sound() { return "woof"; } void fetch() { printf("fetching\n"); } };
struct Cat : Animal { const char *sound() { return "meow"; } };

int main()
{
    for (int i = 0; i <= 3; i++) printf("level1(%d) = %d\n", i, level1(i));
    try {
        try {
            level3(4);
        } catch (int) {
            printf("wrong handler\n");
        }
    } catch (...) {
        printf("caught something else\n");
    }
    try {
        try { throw IOError("inner"); }
        catch (Error &e) { printf("rethrowing %s\n", e.msg); throw; }
    } catch (IOError &e) {
        printf("outer got %s %s\n", e.kind(), e.msg);
    }
    Animal *zoo[3] = { new Dog, new Cat, new Animal };
    for (int k = 0; k < 3; k++) {
        printf("%s says %s", typeid(*zoo[k]).name(), zoo[k]->sound());
        Dog *d = dynamic_cast<Dog *>(zoo[k]);
        if (d) { printf(" - is a dog: "); d->fetch(); }
        else printf(" - not a dog\n");
    }
    printf("typeid equal %d %d\n", typeid(*zoo[0]) == typeid(Dog), typeid(int) == typeid(long));
    try {
        Cat &c = dynamic_cast<Cat &>(*zoo[0]);
        printf("no exception %s\n", c.sound());
    } catch (Bad_cast &) {
        printf("bad_cast thrown\n");
    }
    int x = static_cast<int>(3.7);
    const char *cs = "abc";
    char *ms = const_cast<char *>(cs);
    long addr = reinterpret_cast<long>(zoo[0]) != 0;
    printf("%d %c %ld\n", x, ms[1], addr);
    for (int k = 0; k < 3; k++) delete zoo[k];
    return 0;
}
