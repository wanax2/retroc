/* iomanip.h - RetroC (Turbo C++ / Borland C++ compatible parameterized manipulators) */
#ifndef __IOMANIP_H
#define __IOMANIP_H
#include <_defs.h>
#include <iostream.h>

class smanip_int {
public:
    ios &(*fn)(ios &, int);
    int arg;
    smanip_int(ios &(*f)(ios &, int), int a) : fn(f), arg(a) {}
    friend ostream &operator<<(ostream &s, const smanip_int &m) { (*m.fn)(s, m.arg); return s; }
    friend istream &operator>>(istream &s, const smanip_int &m) { (*m.fn)(s, m.arg); return s; }
};
class smanip_long {
public:
    ios &(*fn)(ios &, long);
    long arg;
    smanip_long(ios &(*f)(ios &, long), long a) : fn(f), arg(a) {}
    friend ostream &operator<<(ostream &s, const smanip_long &m) { (*m.fn)(s, m.arg); return s; }
    friend istream &operator>>(istream &s, const smanip_long &m) { (*m.fn)(s, m.arg); return s; }
};

smanip_int setw(int n);
smanip_int setprecision(int n);
smanip_int setfill(int c);
smanip_int setbase(int b);
smanip_long setiosflags(long f);
smanip_long resetiosflags(long f);
#endif
