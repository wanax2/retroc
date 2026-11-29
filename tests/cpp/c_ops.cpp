// operator overloading, references, copy constructors, temporaries, conversions
#include <stdio.h>
#include <string.h>

class Complex {
    double re, im;
public:
    Complex(double r = 0, double i = 0) : re(r), im(i) {}
    Complex operator+(const Complex &o) const { return Complex(re + o.re, im + o.im); }
    Complex operator-(const Complex &o) const { return Complex(re - o.re, im - o.im); }
    Complex operator*(const Complex &o) const { return Complex(re * o.re - im * o.im, re * o.im + im * o.re); }
    Complex &operator+=(const Complex &o) { re += o.re; im += o.im; return *this; }
    Complex operator-() const { return Complex(-re, -im); }
    int operator==(const Complex &o) const { return re == o.re && im == o.im; }
    double real() const { return re; }
    double imag() const { return im; }
    friend Complex operator*(double d, const Complex &c);
    void print(const char *label) const { printf("%s = (%g, %g)\n", label, re, im); }
};
Complex operator*(double d, const Complex &c) { return Complex(d * c.re, d * c.im); }

class String {
    char *s;
    int len;
public:
    static int live;
    String(const char *p = "") { len = strlen(p); s = new char[len + 1]; strcpy(s, p); live++; }
    String(const String &o) { len = o.len; s = new char[len + 1]; strcpy(s, o.s); live++; }
    ~String() { delete[] s; live--; }
    String &operator=(const String &o) {
        if (this != &o) { delete[] s; len = o.len; s = new char[len + 1]; strcpy(s, o.s); }
        return *this;
    }
    String operator+(const String &o) const {
        char *t = new char[len + o.len + 1];
        strcpy(t, s); strcat(t, o.s);
        String r(t);
        delete[] t;
        return r;
    }
    char &operator[](int i) { return s[i]; }
    operator const char *() const { return s; }
    int length() const { return len; }
};
int String::live = 0;

void swap(int &a, int &b) { int t = a; a = b; b = t; }
int &pick(int &a, int &b, int first) { return first ? a : b; }

struct Vec { int x, y; Vec(int a, int b) : x(a), y(b) {} };
Vec operator+(Vec a, Vec b) { return Vec(a.x + b.x, a.y + b.y); }

int main()
{
    Complex a(1, 2), b(3, -1);
    Complex c = a + b;
    c.print("a+b");
    (a * b).print("a*b");
    (2.0 * a).print("2a");
    (-a).print("-a");
    c += a;
    c.print("c+=a");
    printf("eq %d %d\n", a == Complex(1, 2), a == b);
    Complex d = 5;     // converting constructor
    d.print("d");

    int x = 1, y = 2;
    swap(x, y);
    printf("swap %d %d\n", x, y);
    pick(x, y, 1) = 10;
    pick(x, y, 0) += 5;
    printf("pick %d %d\n", x, y);
    int &rx = x;
    rx++;
    printf("ref %d\n", x);

    {
        String s1("hello"), s2(" world");
        String s3 = s1 + s2;
        printf("%s %d\n", (const char *)s3, s3.length());
        s3[0] = 'H';
        String s4;
        s4 = s3;
        printf("%s live=%d\n", (const char *)s4, String::live);
        String s5(s4);
        printf("%s\n", (const char *)s5);
    }
    printf("live after=%d\n", String::live);
    Vec v = Vec(1, 2) + Vec(10, 20);
    printf("vec %d %d\n", v.x, v.y);
    return 0;
}
