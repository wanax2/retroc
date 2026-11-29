/* complex.h - RetroC (Turbo C++ / Borland C++ compatible complex numbers) */
#ifndef __COMPLEX_H
#define __COMPLEX_H
#include <_defs.h>
#include <math.h>
#include <iostream.h>

class complex {
    double re, im;
public:
    complex() : re(0), im(0) {}
    complex(double r, double i = 0) : re(r), im(i) {}

    friend double real(const complex &z) { return z.re; }
    friend double imag(const complex &z) { return z.im; }
    friend double abs(const complex &z) { return sqrt(z.re * z.re + z.im * z.im); }
    friend double norm(const complex &z) { return z.re * z.re + z.im * z.im; }
    friend double arg(const complex &z) { return (z.re == 0 && z.im == 0) ? 0.0 : atan2(z.im, z.re); }
    friend complex conj(const complex &z) { return complex(z.re, -z.im); }
    friend complex polar(double mag, double angle = 0) { return complex(mag * cos(angle), mag * sin(angle)); }

    friend complex operator+(const complex &a, const complex &b) { return complex(a.re + b.re, a.im + b.im); }
    friend complex operator+(double a, const complex &b) { return complex(a + b.re, b.im); }
    friend complex operator+(const complex &a, double b) { return complex(a.re + b, a.im); }
    friend complex operator-(const complex &a, const complex &b) { return complex(a.re - b.re, a.im - b.im); }
    friend complex operator-(double a, const complex &b) { return complex(a - b.re, -b.im); }
    friend complex operator-(const complex &a, double b) { return complex(a.re - b, a.im); }
    friend complex operator*(const complex &a, const complex &b) { return complex(a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re); }
    friend complex operator*(const complex &a, double b) { return complex(a.re * b, a.im * b); }
    friend complex operator*(double a, const complex &b) { return complex(a * b.re, a * b.im); }
    friend complex operator/(const complex &a, const complex &b) {
        double d = b.re * b.re + b.im * b.im;
        return complex((a.re * b.re + a.im * b.im) / d, (a.im * b.re - a.re * b.im) / d);
    }
    friend complex operator/(const complex &a, double b) { return complex(a.re / b, a.im / b); }
    friend complex operator/(double a, const complex &b) { return complex(a, 0) / b; }
    friend int operator==(const complex &a, const complex &b) { return a.re == b.re && a.im == b.im; }
    friend int operator!=(const complex &a, const complex &b) { return a.re != b.re || a.im != b.im; }
    complex operator-() const { return complex(-re, -im); }
    complex operator+() const { return *this; }
    complex &operator+=(const complex &z) { re += z.re; im += z.im; return *this; }
    complex &operator-=(const complex &z) { re -= z.re; im -= z.im; return *this; }
    complex &operator*=(const complex &z) { double r = re * z.re - im * z.im; im = re * z.im + im * z.re; re = r; return *this; }
    complex &operator/=(const complex &z) { *this = *this / z; return *this; }

    friend complex exp(const complex &z) { double e = ::exp(z.re); return complex(e * ::cos(z.im), e * ::sin(z.im)); }
    friend complex log(const complex &z) { return complex(::log(abs(z)), arg(z)); }
    friend complex sqrt(const complex &z) {
        double m = abs(z);
        double r = ::sqrt((m + z.re) / 2), i = ::sqrt((m - z.re) / 2);
        return complex(r, z.im < 0 ? -i : i);
    }
    friend complex pow(const complex &b, const complex &e) {
        if (b.re == 0 && b.im == 0) return complex(0, 0);
        return exp(e * log(b));
    }
    friend complex pow(const complex &b, double e) { return pow(b, complex(e, 0)); }
    friend complex pow(double b, const complex &e) { return pow(complex(b, 0), e); }
    friend complex sin(const complex &z) { return complex(::sin(z.re) * ::cosh(z.im), ::cos(z.re) * ::sinh(z.im)); }
    friend complex cos(const complex &z) { return complex(::cos(z.re) * ::cosh(z.im), -::sin(z.re) * ::sinh(z.im)); }
    friend complex tan(const complex &z) { return sin(z) / cos(z); }
    friend complex sinh(const complex &z) { return complex(::sinh(z.re) * ::cos(z.im), ::cosh(z.re) * ::sin(z.im)); }
    friend complex cosh(const complex &z) { return complex(::cosh(z.re) * ::cos(z.im), ::sinh(z.re) * ::sin(z.im)); }
    friend complex tanh(const complex &z) { return sinh(z) / cosh(z); }
    friend complex log10(const complex &z) { return log(z) / ::log(10.0); }

    friend ostream &operator<<(ostream &os, const complex &z) { return os << '(' << z.re << ", " << z.im << ')'; }
    friend istream &operator>>(istream &is, complex &z) {
        double r = 0, i = 0;
        char c = 0;
        is >> c;
        if (c == '(') {
            is >> r >> c;
            if (c == ',') is >> i >> c;
        } else { is.putback(c); is >> r; }
        z = complex(r, i);
        return is;
    }
};
#endif
