// globals with constructors, static members, default arguments, arrays of objects, nested types
#include <stdio.h>
#include <string.h>

class Tracer {
    char tag[24];
public:
    static int count;
    Tracer(const char *t = "anon") { strcpy(tag, t); count++; printf("+%s\n", tag); }
    Tracer(const Tracer &o) { strcpy(tag, o.tag); strcat(tag, "'"); count++; printf("+%s (copy)\n", tag); }
    ~Tracer() { count--; printf("-%s\n", tag); }
    const char *name() const { return tag; }
};
int Tracer::count = 0;

Tracer g1("global1");
Tracer g2("global2");
int computed = strlen("dynamic") * 3;

class Stack {
public:
    enum { MAX = 8 };
    struct Node { int v; Node *next; };
private:
    Node *top;
    int n;
public:
    Stack() : top(0), n(0) {}
    ~Stack() { while (top) { Node *t = top; top = top->next; delete t; } }
    void push(int v) { Node *p = new Node; p->v = v; p->next = top; top = p; n++; }
    int pop() { Node *p = top; int v = p->v; top = p->next; delete p; n--; return v; }
    int size() const { return n; }
    int full() const { return n >= MAX; }
};

int add(int a, int b = 10, int c = 100) { return a + b + c; }

struct Point {
    int x, y;
    Point(int a = 0, int b = 0) { x = a; y = b; }
};

class Line {
    Point a, b;
    Tracer t;
public:
    Line(int x1, int y1, int x2, int y2) : a(x1, y1), b(x2, y2), t("line") {}
    int len2() const { return (b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y); }
};

void byValue(Tracer t) { printf("in byValue %s\n", t.name()); }

int counter()
{
    static int calls = 0;
    static Tracer once("static-local");
    return ++calls;
}

int main()
{
    printf("main starts, count=%d computed=%d\n", Tracer::count, computed);
    printf("%d %d %d\n", add(1), add(1, 2), add(1, 2, 3));
    Stack s;
    for (int i = 0; i < 5; i++) s.push(i * i);
    printf("size %d full %d max %d\n", s.size(), s.full(), Stack::MAX);
    while (s.size()) printf("%d ", s.pop());
    printf("\n");
    Point pts[3];
    printf("pts %d %d\n", pts[2].x, pts[2].y);
    Point *pa = new Point[4];
    pa[3] = Point(7, 8);
    printf("pa %d %d\n", pa[3].x, pa[3].y);
    delete[] pa;
    Tracer *ta = new Tracer[2];
    delete[] ta;
    Line ln(0, 0, 3, 4);
    printf("len2 %d\n", ln.len2());
    Tracer local("local");
    byValue(local);
    counter(); counter();
    printf("calls %d\n", counter());
    Stack::Node nd;
    nd.v = 42;
    printf("node %d\n", nd.v);
    printf("count=%d\n", Tracer::count);
    return 0;
}
