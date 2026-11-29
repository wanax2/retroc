// Borland C++ 5 features: bool, namespaces, explicit/mutable
#include <stdio.h>

namespace Geometry {
    const double PI = 3.14159;
    struct Point { double x, y; };
    double dist2(Point a, Point b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }
    namespace Detail { int calls = 0; int bump() { return ++calls; } }
    int area(int w, int h);
}
int Geometry::area(int w, int h) { Detail::bump(); return w * h; }

namespace Util {
    int twice(int x) { return 2 * x; }
}
namespace Util {
    int thrice(int x) { return 3 * x; }
}
namespace U = Util;

class Counter {
    mutable int reads;
    int value;
public:
    explicit Counter(int v) : reads(0), value(v) {}
    int get() const { reads++; return value; }
    int readCount() const { return reads; }
    bool positive() const { return value > 0; }
};

bool isEven(int n) { return n % 2 == 0; }

int main()
{
    Geometry::Point a = {0, 0}, b = {3, 4};
    printf("dist2 %g pi %.5f area %d calls %d\n", Geometry::dist2(a, b), Geometry::PI, Geometry::area(2, 3), Geometry::Detail::calls);
    using namespace Util;
    printf("%d %d %d\n", twice(5), thrice(5), U::twice(1));
    using Geometry::Point;
    Point p = {1, 2};
    printf("p %g %g\n", p.x, p.y);
    bool t = true, f = false;
    bool e = isEven(10);
    printf("bool %d %d %d %d size %d\n", t, f, e, !e, (int)sizeof(bool));
    bool b2 = 42;
    printf("normalized %d\n", (int)b2);
    Counter c(-3);
    c.get(); c.get();
    printf("reads %d positive %d\n", c.readCount(), c.positive());
    if (c.positive() || isEven(4)) printf("logic ok\n");
    return 0;
}
