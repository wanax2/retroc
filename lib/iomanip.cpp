// iomanip.cpp - parameterized manipulators
#include <iomanip.h>

static ios &__setw(ios &s, int n) { s.width(n); return s; }
static ios &__setprecision(ios &s, int n) { s.precision(n); return s; }
static ios &__setfill(ios &s, int c) { s.fill((char)c); return s; }
static ios &__setbase(ios &s, int b)
{
    s.setf(b == 16 ? ios::hex : b == 8 ? ios::oct : b == 10 ? ios::dec : 0, ios::basefield);
    return s;
}
static ios &__setiosflags(ios &s, long f) { s.setf(f); return s; }
static ios &__resetiosflags(ios &s, long f) { s.unsetf(f); return s; }

smanip_int setw(int n) { return smanip_int(__setw, n); }
smanip_int setprecision(int n) { return smanip_int(__setprecision, n); }
smanip_int setfill(int c) { return smanip_int(__setfill, c); }
smanip_int setbase(int b) { return smanip_int(__setbase, b); }
smanip_long setiosflags(long f) { return smanip_long(__setiosflags, f); }
smanip_long resetiosflags(long f) { return smanip_long(__resetiosflags, f); }
