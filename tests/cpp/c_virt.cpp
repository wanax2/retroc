// virtual functions, single and multiple inheritance, virtual destructors
#include <stdio.h>
#include <string.h>

class Shape {
protected:
    char name[16];
public:
    Shape(const char *n) { strcpy(name, n); printf("Shape(%s)\n", name); }
    virtual ~Shape() { printf("~Shape(%s)\n", name); }
    virtual double area() const = 0;
    virtual void describe() const { printf("%s area=%.2f\n", name, area()); }
    const char *getName() const { return name; }
};

class Rect : public Shape {
    double w, h;
public:
    Rect(double w_, double h_) : Shape("rect"), w(w_), h(h_) {}
    ~Rect() { printf("~Rect\n"); }
    double area() const { return w * h; }
};

class Square : public Rect {
public:
    Square(double s) : Rect(s, s) { strcpy(name, "square"); }
    void describe() const { printf("Square! "); Rect::describe(); }
};

class Circle : public Shape {
    double r;
public:
    Circle(double r_) : Shape("circle"), r(r_) {}
    double area() const { return 3.14159 * r * r; }
};

struct Printable {
    int pid;
    Printable() : pid(7) {}
    virtual void print() { printf("Printable %d\n", pid); }
    virtual ~Printable() {}
};

class Fancy : public Circle, public Printable {
public:
    Fancy() : Circle(1.0) {}
    void print() { printf("Fancy %s %.2f pid=%d\n", getName(), area(), pid); }
};

void show(Shape &s) { s.describe(); }
void showp(Printable *p) { p->print(); }

int main()
{
    Shape *shapes[4];
    shapes[0] = new Rect(2, 3);
    shapes[1] = new Square(4);
    shapes[2] = new Circle(1);
    Fancy *f = new Fancy;
    shapes[3] = f;
    int i;
    for (i = 0; i < 4; i++) shapes[i]->describe();
    show(*shapes[1]);
    showp(f);
    Printable *pp = f;
    printf("adjusted %d\n", (char *)pp != (char *)f);
    pp->print();
    for (i = 0; i < 4; i++) delete shapes[i];
    {
        Square sq(5);
        Shape &r = sq;
        printf("%.1f\n", r.area());
    }
    return 0;
}
