#include <complex.h>
int main()
{
    complex a(1, 2), b(3, -1), c;
    c = a * b + 2.0;
    cout << a << " " << b << " " << c << " " << a / b << endl;
    cout << abs(complex(3, 4)) << " " << norm(a) << " " << conj(a) << " " << real(c) << " " << imag(c) << endl;
    complex s = sqrt(complex(-4, 0));
    cout << s << " " << exp(complex(0, 0)) << " " << (a == complex(1, 2)) << endl;
    return 0;
}
