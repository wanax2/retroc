// shapes.cpp - object-oriented BGI demo for RetroC (Turbo C++ style)
#include <graphics.h>
#include <iostream.h>
#include <conio.h>
#include <math.h>
#include <stdlib.h>

class Shape {
protected:
    int x, y, color;
public:
    Shape(int x_, int y_, int c) : x(x_), y(y_), color(c) {}
    virtual ~Shape() {}
    virtual void draw() const = 0;
    virtual const char *name() const = 0;
    void moveBy(int dx, int dy) { x += dx; y += dy; }
};

class Circle : public Shape {
    int r;
public:
    Circle(int x, int y, int r_, int c) : Shape(x, y, c), r(r_) {}
    void draw() const { setcolor(color); setfillstyle(SOLID_FILL, color); fillellipse(x, y, r, r); }
    const char *name() const { return "circle"; }
};

class Box : public Shape {
    int w, h;
public:
    Box(int x, int y, int w_, int h_, int c) : Shape(x, y, c), w(w_), h(h_) {}
    void draw() const { setfillstyle(HATCH_FILL + color % 6, color); bar3d(x, y, x + w, y + h, 10, 1); }
    const char *name() const { return "box"; }
};

class Star : public Shape {
    int r, points;
public:
    Star(int x, int y, int r_, int n, int c) : Shape(x, y, c), r(r_), points(n) {}
    void draw() const {
        int pts[2 * 2 * 12 + 2];
        int n = points * 2;
        for (int i = 0; i <= n; i++) {
            double a = i * 3.14159265 / points - 3.14159265 / 2;
            int rr = (i % 2) ? r / 2 : r;
            pts[2 * i] = x + (int)(rr * cos(a));
            pts[2 * i + 1] = y + (int)(rr * sin(a));
        }
        setcolor(WHITE);
        setfillstyle(SOLID_FILL, color);
        fillpoly(n + 1, pts);
    }
    const char *name() const { return "star"; }
};

template <class T, int N>
class Collection {
    T items[N];
    int count;
public:
    Collection() : count(0) {}
    ~Collection() { for (int i = 0; i < count; i++) delete items[i]; }
    void add(T t) { if (count < N) items[count++] = t; }
    int size() const { return count; }
    T operator[](int i) const { return items[i]; }
};

int main()
{
    int gd = DETECT, gm;
    initgraph(&gd, &gm, "");
    if (graphresult() != grOk) { cerr << "graphics error" << endl; return 1; }
    int mx = getmaxx(), my = getmaxy();
    Collection<Shape *, 16> scene;
    for (int i = 0; i < 5; i++) {
        scene.add(new Circle(60 + i * 120, my / 4, 30 + i * 4, i + 9));
        scene.add(new Box(30 + i * 120, my / 2 - 20, 60, 50, i + 1));
        scene.add(new Star(60 + i * 120, my * 3 / 4 + 20, 45, 5 + i, i + 10));
    }
    setbkcolor(BLUE);
    cleardevice();
    for (int k = 0; k < scene.size(); k++) scene[k]->draw();
    settextstyle(DEFAULT_FONT, HORIZ_DIR, 2);
    settextjustify(CENTER_TEXT, TOP_TEXT);
    setcolor(YELLOW);
    outtextxy(mx / 2, 8, "RetroC C++ shapes");
    settextstyle(DEFAULT_FONT, HORIZ_DIR, 1);
    outtextxy(mx / 2, my - 16, "Press any key");
    getch();
    closegraph();
    cout << scene.size() << " shapes drawn" << endl;
    return 0;
}
