// pointers to members, virtual base classes
#include <stdio.h>

struct Calc {
    int a, b;
    Calc(int x, int y) : a(x), b(y) {}
    int add() { return a + b; }
    int mul() { return a * b; }
    virtual int op(int k) { return a * k; }
    int scaled(int k) const { return (a + b) * k; }
};
struct Calc2 : Calc {
    Calc2() : Calc(5, 6) {}
    int op(int k) { return b * k + 1000; }
};

typedef int (Calc::*BinOp)();

int apply(Calc &c, BinOp f) { return (c.*f)(); }

struct Base {
    int id;
    Base(int i = 0) : id(i) { printf("Base(%d)\n", i); }
    virtual ~Base() { printf("~Base(%d)\n", id); }
    virtual const char *who() { return "Base"; }
};
struct Left : virtual Base {
    int l;
    Left() : Base(1), l(10) { printf("Left\n"); }
    ~Left() { printf("~Left\n"); }
    const char *who() { return "Left"; }
};
struct Right : virtual Base {
    int r;
    Right() : Base(2), r(20) { printf("Right\n"); }
    ~Right() { printf("~Right\n"); }
};
struct Bottom : Left, Right {
    int bt;
    Bottom() : Base(99), bt(30) { printf("Bottom\n"); }
    ~Bottom() { printf("~Bottom\n"); }
};

int main()
{
    Calc c(3, 4);
    BinOp ops[2] = { &Calc::add, &Calc::mul };
    for (int i = 0; i < 2; i++) printf("op%d = %d\n", i, apply(c, ops[i]));
    int Calc::*pm = &Calc::b;
    printf("b via pm = %d\n", c.*pm);
    c.*pm = 40;
    printf("b now %d\n", c.b);
    int (Calc::*v)(int) = &Calc::op;
    Calc2 c2;
    Calc *pc = &c2;
    printf("virtual through pm: %d %d\n", (c.*v)(2), (pc->*v)(2));
    int (Calc::*sc)(int) const = &Calc::scaled;
    printf("const member: %d\n", (c.*sc)(10));
    printf("null %d\n", pm == 0);

    {
        Bottom b;
        printf("id=%d l=%d r=%d bt=%d who=%s\n", b.id, b.l, b.r, b.bt, b.who());
        Base *bp = &b;
        Left *lp = &b;
        Right *rp = &b;
        printf("via base: %d %s; via right: %d %d\n", bp->id, bp->who(), rp->id, rp->r);
        lp->id = 7;
        printf("shared base: %d %d\n", rp->id, b.id);
    }
    {
        Base *p = new Bottom;
        printf("%s\n", p->who());
        delete p;
    }
    return 0;
}
