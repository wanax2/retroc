/* math.c - floating point library on the 8087 */
#include <math.h>
#include <errno.h>

double _huge_dble = 1.0e308 * 10.0;

#if defined(__WIN64__)
/* portable replacements for the 8087 primitives used below (SSE2 has no transcendental ops) */
static double _pow2i(int e)            /* 2^e for -1022 <= e <= 1023 */
{
    double r;
    unsigned long long b = (unsigned long long)(e + 1023) << 52;
    *(unsigned long long *)&r = b;
    return r;
}
static double _x_fscale(double x, double fe)
{
    int e = (int)fe;
    while (e > 1000) { x *= _pow2i(1000); e -= 1000; if (x > 1.0e308 || x < -1.0e308) return x; }
    while (e < -1000) { x *= _pow2i(-1000); e += 1000; if (x == 0.0) return x; }
    return x * _pow2i(e);
}
static double _trunc(double x)
{
    if (x >= 4503599627370496.0 || x <= -4503599627370496.0 || x != x) return x;
    return (double)(long long)x;
}
double floor(double x) { double t = _trunc(x); return t > x ? t - 1.0 : t; }
double ceil(double x) { double t = _trunc(x); return t < x ? t + 1.0 : t; }
static double _x_fprem(double x, double y)
{
    /* exact remainder by aligned subtraction, like FPREM */
    double ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    while (ax >= ay) {
        double t = ay;
        while (t * 2.0 <= ax && t < 8.0e307) t *= 2.0;
        ax -= t;
    }
    return x < 0 ? -ax : ax;
}
static double _x_f2xm1(double f)      /* 2^f - 1, |f| <= 1 */
{
    double x = f * M_LN2, term = x, sum = x;
    int n;
    for (n = 2; n < 30; n++) { term *= x / n; sum += term; if (term < 1e-20 && term > -1e-20) break; }
    return sum;
}
static double _x_fyl2x(double y, double x)   /* y * log2(x), x > 0 */
{
    unsigned long long b = *(unsigned long long *)&x;
    int e = (int)((b >> 52) & 0x7FF);
    double m, s, s2, t, sum;
    int n;
    if (e == 0) { x *= 18014398509481984.0; b = *(unsigned long long *)&x; e = (int)((b >> 52) & 0x7FF) - 54; }
    e -= 1023;
    b = (b & 0x000FFFFFFFFFFFFFULL) | 0x3FF0000000000000ULL;
    m = *(double *)&b;                  /* 1 <= m < 2 */
    if (m > M_SQRT2) { m *= 0.5; e++; }
    s = (m - 1.0) / (m + 1.0); s2 = s * s; t = s; sum = s;
    for (n = 3; n < 60; n += 2) { t *= s2; sum += t / n; if (t < 1e-20 && t > -1e-20) break; }
    return y * ((double)e + 2.0 * sum * M_LOG2E);
}
static double _x_fpatan(double a, double b)  /* atan(a / b), 0 <= a <= b */
{
    double z = a / b, off = 0.0, z2, t, sum;
    int n;
    if (z > 0.41421356237309504880) { off = M_PI_4; z = (z - 1.0) / (z + 1.0); }
    z2 = z * z; t = z; sum = z;
    for (n = 3; n < 80; n += 2) { t *= -z2; sum += t / n; if (t < 1e-20 && t > -1e-20) break; }
    return off + sum;
}
#define __fscale__ _x_fscale
#define __fprem__ _x_fprem
#define __f2xm1__ _x_f2xm1
#define __fyl2x__ _x_fyl2x
#define __fpatan__ _x_fpatan
#else
static double _round(double x, unsigned rc)
{
    unsigned old = __fstcw__();
    double r;
    __fldcw__((old & 0xF3FF) | rc);
    r = __frndint__(x);
    __fldcw__(old);
    return r;
}

double floor(double x) { return _round(x, 0x0400); }
double ceil(double x) { return _round(x, 0x0800); }
static double _trunc(double x) { return _round(x, 0x0C00); }
#endif
double fabs(double x) { return __fabs__(x); }

double sqrt(double x)
{
    if (x < 0.0) { errno = EDOM; return 0.0; }
    return __fsqrt__(x);
}

double fmod(double x, double y)
{
    if (y == 0.0) { errno = EDOM; return 0.0; }
    return __fprem__(x, y);
}

double modf(double x, double *ip)
{
    double t = _trunc(x);
    *ip = t;
    return x - t;
}

double ldexp(double x, int e) { return __fscale__(x, (double)e); }

double frexp(double x, int *e)
{
    unsigned short *w = (unsigned *)&x;
    int ex;
    if (x == 0.0) { *e = 0; return 0.0; }
    ex = (w[3] >> 4) & 0x7FF;
    if (ex == 0) { x *= 18014398509481984.0; ex = ((w[3] >> 4) & 0x7FF) - 54; }
    *e = ex - 1022;
    w[3] = (w[3] & 0x800F) | (1022 << 4);
    return x;
}

double exp(double x)
{
    double t, n, f, r;
    if (x > 709.7) { errno = ERANGE; return HUGE_VAL; }
    if (x < -745.0) return 0.0;
    t = x * M_LOG2E;
    n = floor(t);
    f = t - n;                          /* 0 <= f < 1 */
    if (f > 0.5) r = (__f2xm1__(f - 0.5) + 1.0) * M_SQRT2;
    else r = __f2xm1__(f) + 1.0;
    return __fscale__(r, n);
}

static double _exp2(double t)
{
    double n = floor(t), f = t - n, r;
    if (f > 0.5) r = (__f2xm1__(f - 0.5) + 1.0) * M_SQRT2;
    else r = __f2xm1__(f) + 1.0;
    return __fscale__(r, n);
}

double log(double x)
{
    if (x <= 0.0) { errno = x == 0.0 ? ERANGE : EDOM; return -HUGE_VAL; }
    return __fyl2x__(M_LN2, x);
}

double log10(double x)
{
    if (x <= 0.0) { errno = x == 0.0 ? ERANGE : EDOM; return -HUGE_VAL; }
    return __fyl2x__(0.30102999566398119521, x);
}

double pow(double x, double y)
{
    double yi;
    int neg = 0;
    if (y == 0.0) return 1.0;
    if (x == 0.0) { if (y < 0.0) { errno = EDOM; return HUGE_VAL; } return 0.0; }
    if (x < 0.0) {
        yi = floor(y);
        if (yi != y) { errno = EDOM; return 0.0; }
        x = -x;
        neg = fmod(yi, 2.0) != 0.0;
    }
    /* exact for small integer powers */
    if (y == floor(y) && fabs(y) <= 64.0) {
        double r = 1.0, b = x;
        int n = (int)fabs(y);
        while (n) { if (n & 1) r *= b; b *= b; n >>= 1; }
        if (y < 0.0) r = 1.0 / r;
        return neg ? -r : r;
    }
    {
        double t = __fyl2x__(y, x);
        double r;
        if (t > 1023.9) { errno = ERANGE; return neg ? -HUGE_VAL : HUGE_VAL; }
        r = _exp2(t);
        return neg ? -r : r;
    }
}

double pow10(int p) { return pow(10.0, (double)p); }

/* sin/cos by argument reduction to [-pi/4, pi/4] and minimax-quality Taylor series */
static double _sinpoly(double x)
{
    double x2 = x * x;
    return x * (1.0 + x2 * (-1.66666666666666324348e-01 + x2 * (8.33333333332248946124e-03 + x2 * (-1.98412698298579493134e-04 +
           x2 * (2.75573137070700676789e-06 + x2 * (-2.50507602534068634195e-08 + x2 * 1.58969099521155010221e-10))))));
}
static double _cospoly(double x)
{
    double x2 = x * x;
    return 1.0 + x2 * (-0.5 + x2 * (4.16666666666666019037e-02 + x2 * (-1.38888888888741095749e-03 + x2 * (2.48015872894767294178e-05 +
           x2 * (-2.75573143513906633035e-07 + x2 * (2.08757232129817482790e-09 + x2 * -1.13596475577881948265e-11))))));
}

static double _reduce(double x, int *q)
{
    double n = floor(x / M_PI_2 + 0.5);
    double r = (x - n * 1.57079632673412561417e+00) - n * 6.07710050650619224932e-11;
    double m = fmod(n, 4.0);
    if (m < 0) m += 4.0;
    *q = (int)m;
    return r;
}

double sin(double x)
{
    int q;
    double r = _reduce(x, &q);
    switch (q) {
    case 0: return _sinpoly(r);
    case 1: return _cospoly(r);
    case 2: return -_sinpoly(r);
    default: return -_cospoly(r);
    }
}

double cos(double x)
{
    int q;
    double r = _reduce(x, &q);
    switch (q) {
    case 0: return _cospoly(r);
    case 1: return -_sinpoly(r);
    case 2: return -_cospoly(r);
    default: return _sinpoly(r);
    }
}

double tan(double x)
{
    double c = cos(x);
    if (c == 0.0) { errno = ERANGE; return HUGE_VAL; }
    return sin(x) / c;
}

double atan(double x)
{
    double a = fabs(x), r;
    if (a == 1.0) r = M_PI_4;
    else if (a < 1.0) r = __fpatan__(a, 1.0);
    else r = M_PI_2 - __fpatan__(1.0, a);
    return x < 0.0 ? -r : r;
}

double atan2(double y, double x)
{
    if (x == 0.0) {
        if (y == 0.0) { errno = EDOM; return 0.0; }
        return y > 0.0 ? M_PI_2 : -M_PI_2;
    }
    if (x > 0.0) return atan(y / x);
    if (y >= 0.0) return atan(y / x) + M_PI;
    return atan(y / x) - M_PI;
}

double asin(double x)
{
    if (x > 1.0 || x < -1.0) { errno = EDOM; return 0.0; }
    if (x == 1.0) return M_PI_2;
    if (x == -1.0) return -M_PI_2;
    return atan(x / sqrt(1.0 - x * x));
}

double acos(double x)
{
    if (x > 1.0 || x < -1.0) { errno = EDOM; return 0.0; }
    return M_PI_2 - asin(x);
}

double sinh(double x) { double e = exp(x); return (e - 1.0 / e) * 0.5; }
double cosh(double x) { double e = exp(x); return (e + 1.0 / e) * 0.5; }
double tanh(double x)
{
    double e;
    if (x > 20.0) return 1.0;
    if (x < -20.0) return -1.0;
    e = exp(2.0 * x);
    return (e - 1.0) / (e + 1.0);
}

double hypot(double x, double y) { return sqrt(x * x + y * y); }
double cabs(struct complex z) { return hypot(z.x, z.y); }

double poly(double x, int degree, double coeffs[])
{
    double r = coeffs[degree];
    while (--degree >= 0) r = r * x + coeffs[degree];
    return r;
}

int matherr(struct exception *e) { (void)e; return 0; }

#if defined(__WIN64__)
unsigned _control87(unsigned newcw, unsigned mask) { (void)newcw; (void)mask; return 0x137F; }
unsigned _clear87(void) { return 0; }
unsigned _status87(void) { return 0; }
void _fpreset(void) { }
#else
unsigned _control87(unsigned newcw, unsigned mask)
{
    unsigned cw = __fstcw__();
    if (mask) { cw = (cw & ~mask) | (newcw & mask); __fldcw__(cw); }
    return cw;
}
unsigned _clear87(void) { unsigned sw = 0; __emit__(0x9B, 0xDB, 0xE2); return sw; }
unsigned _status87(void) { return 0; }
void _fpreset(void) { __emit__(0x9B, 0xDB, 0xE3); }

#endif
