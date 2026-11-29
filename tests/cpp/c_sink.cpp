// assorted C++ features
#include <iostream.h>
#include <stdio.h>
#include <string.h>

class Outer {
public:
    enum Color { RED, GREEN = 5, BLUE };
    class Inner {
        int v;
    public:
        Inner(int x) : v(x) {}
        int get() const;
        static int scale;
    };
    static Color favorite() { return GREEN; }
    static const char *colorName(Color c);
};
int Outer::Inner::scale = 3;
int Outer::Inner::get() const { return v * scale; }
const char *Outer::colorName(Color c) { return c == RED ? "red" : c == GREEN ? "green" : "blue"; }

const char *describe(int) { return "int"; }
const char *describe(long) { return "long"; }
const char *describe(double) { return "double"; }
const char *describe(const char *) { return "string"; }
const char *describe(Outer::Color) { return "Color"; }
const char *describe(char) { return "char"; }

struct Functor {
    int base;
    Functor(int b) : base(b) {}
    int operator()(int x) const { return base + x; }
    int operator()(int x, int y) const { return base + x * y; }
};

struct Pool {
    static int news, deletes;
    int payload[4];
    void *operator new(size_t n) { news++; return ::operator new(n); }
    void operator delete(void *p) { deletes++; ::operator delete(p); }
};
int Pool::news = 0, Pool::deletes = 0;

struct SelfDestruct {
    int *flag;
    SelfDestruct(int *f) : flag(f) {}
    ~SelfDestruct() { *flag = 1; }
    void die() { delete this; }
};

int &counter() { static int n = 0; return n; }

struct Matrix2 {
    double m[2][2];
    Matrix2(double a = 1, double b = 0, double c = 0, double d = 1) { m[0][0] = a; m[0][1] = b; m[1][0] = c; m[1][1] = d; }
    Matrix2 operator*(const Matrix2 &o) const {
        Matrix2 r(0, 0, 0, 0);
        for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) for (int k = 0; k < 2; k++) r.m[i][j] += m[i][k] * o.m[k][j];
        return r;
    }
    double *operator[](int i) { return m[i]; }
};

int main()
{
    Outer::Inner in(7);
    cout << in.get() << ' ' << Outer::colorName(Outer::favorite()) << ' ' << Outer::BLUE << endl;
    cout << describe(1) << ' ' << describe(1L) << ' ' << describe(1.0) << ' ' << describe("s") << ' '
         << describe(Outer::RED) << ' ' << describe('c') << endl;
    Functor f(10);
    cout << f(5) << ' ' << f(2, 3) << endl;
    Pool *p = new Pool, *q = new Pool;
    delete p; delete q;
    cout << "pool " << Pool::news << ' ' << Pool::deletes << endl;
    int flag = 0;
    SelfDestruct *sd = new SelfDestruct(&flag);
    sd->die();
    cout << "self destruct " << flag << endl;
    counter() += 5;
    counter()++;
    cout << "counter " << counter() << endl;
    Matrix2 a(1, 2, 3, 4), b(0, 1, 1, 0);
    Matrix2 c = a * b;
    cout << c[0][0] << ' ' << c[0][1] << ' ' << c[1][0] << ' ' << c[1][1] << endl;
    const Outer::Inner ci(2);
    cout << "const " << ci.get() << endl;
    struct Local { int x; int twice() { return 2 * x; } } loc = { 21 };
    cout << "local " << loc.twice() << endl;
    int total = 0, v;
    char text[] = "4 8 15 16 23 42";
    // stream state as condition
    cout << "sizeof " << (sizeof(Outer::Inner) == sizeof(int)) << endl;
    printf("%s\n", cout ? "cout ok" : "cout bad");
    for (int i = 0; i < 3; i++) total += i;
    cout << "total " << total << endl;
    (void)v; (void)text;
    return 0;
}
