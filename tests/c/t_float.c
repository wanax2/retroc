#include <stdio.h>
#include <math.h>
#include <stdlib.h>

double avg(double *v, int n) { double s = 0; int i; for (i = 0; i < n; i++) s += v[i]; return s / n; }
float halve(float f) { return f / 2; }

int main(void)
{
    double d = 3.14159265358979, e;
    float f = 2.5f;
    double v[5];
    int i;
    long l;
    printf("%f %.2f %e %g\n", d, d, d, d);
    printf("%10.3f|%-10.3f|%+.1f\n", d, d, d);
    printf("float %f %f\n", f, halve(f));
    for (i = 0; i < 5; i++) v[i] = i * 1.5;
    printf("avg=%f\n", avg(v, 5));
    printf("sqrt2=%.10f\n", sqrt(2.0));
    printf("sin=%.6f cos=%.6f tan=%.6f\n", sin(1.0), cos(1.0), tan(1.0));
    printf("atan=%.6f atan2=%.6f\n", atan(0.5), atan2(-1.0, -1.0));
    printf("exp=%.6f log=%.6f log10=%.6f\n", exp(1.0), log(10.0), log10(12345.0));
    printf("pow=%.6f %.6f %.1f\n", pow(2.0, 0.5), pow(1.5, 3.7), pow(2.0, 10.0));
    printf("floor=%.1f ceil=%.1f fmod=%.3f fabs=%.2f\n", floor(-2.5), ceil(-2.5), fmod(10.0, 3.3), fabs(-7.25));
    i = (int)d;
    l = (long)(d * 1000000.0);
    printf("conv i=%d l=%ld\n", i, l);
    e = i;
    printf("back=%f\n", e + 0.5);
    printf("cmp=%d %d %d\n", d > 3.0, d < 3.0, d == d);
    printf("neg=%f\n", -d);
    printf("atof=%f strtod=%g\n", atof("12.375"), strtod("-1.5e3", NULL));
    printf("big=%e small=%e\n", 1.23456e100, 9.87e-50);
    printf("g=%g %g %g\n", 0.0001, 123456789.0, 100.0);
    {
        unsigned u = 50000u;
        double x = u;
        printf("uns=%f\n", x);
        u = (unsigned)(x + 1000.0);
        printf("u=%u\n", u);
    }
    printf("asin=%.6f acos=%.6f\n", asin(0.5), acos(0.5));
    printf("sinh=%.6f cosh=%.6f tanh=%.6f\n", sinh(1.0), cosh(1.0), tanh(0.5));
    return 0;
}
