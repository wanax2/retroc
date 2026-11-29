/* math.h - RetroC (Turbo C compatible) */
#ifndef __MATH_H
#define __MATH_H
#include <_defs.h>
#ifdef __cplusplus
extern "C" {
#endif
#define HUGE_VAL _huge_dble
extern double _huge_dble;
#define M_E 2.71828182845904523536
#define M_LOG2E 1.44269504088896340736
#define M_LOG10E 0.434294481903251827651
#define M_LN2 0.693147180559945309417
#define M_LN10 2.30258509299404568402
#define M_PI 3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_PI_4 0.785398163397448309616
#define M_1_PI 0.318309886183790671538
#define M_2_PI 0.636619772367581343076
#define M_1_SQRTPI 0.564189583547756286948
#define M_2_SQRTPI 1.12837916709551257390
#define M_SQRT2 1.41421356237309504880
#define M_SQRT_2 0.707106781186547524401
#define EDOM 33
#define ERANGE 34
struct exception { int type; char *name; double arg1, arg2, retval; };
struct complex { double x, y; };
enum _mexcep { DOMAIN = 1, SING, OVERFLOW, UNDERFLOW, TLOSS, PLOSS };
int abs(int x);
double acos(double x);
double asin(double x);
double atan(double x);
double atan2(double y, double x);
double atof(const char *s);
double cabs(struct complex z);
double ceil(double x);
double cos(double x);
double cosh(double x);
double exp(double x);
double fabs(double x);
double floor(double x);
double fmod(double x, double y);
double frexp(double x, int *exponent);
double hypot(double x, double y);
long labs(long x);
double ldexp(double x, int exponent);
double log(double x);
double log10(double x);
int matherr(struct exception *e);
double modf(double x, double *ipart);
double poly(double x, int degree, double coeffs[]);
double pow(double x, double y);
double pow10(int p);
double sin(double x);
double sinh(double x);
double sqrt(double x);
double tan(double x);
double tanh(double x);
#ifdef __cplusplus
}
#endif
#endif
