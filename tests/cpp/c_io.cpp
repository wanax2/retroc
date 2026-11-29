// iostream, iomanip, fstream, strstream
#include <iostream.h>
#include <iomanip.h>
#include <fstream.h>
#include <strstrea.h>
#include <stdio.h>

struct Point { int x, y; };
ostream &operator<<(ostream &os, const Point &p) { return os << '(' << p.x << ", " << p.y << ')'; }
istream &operator>>(istream &is, Point &p) { return is >> p.x >> p.y; }

int main()
{
    int i = 42, neg = -7;
    long l = 1234567L;
    unsigned u = 65535U;
    double d = 2.0 / 3.0;
    char c = 'Q';
    const char *s = "text";
    cout << i << ' ' << neg << ' ' << l << ' ' << u << ' ' << c << ' ' << s << endl;
    cout << d << ' ' << 1.0 << ' ' << 1e-5 << ' ' << 123456789.0 << ' ' << -0.5 << endl;
    cout << setprecision(3) << d << ' ' << setprecision(10) << d << setprecision(6) << endl;
    cout.setf(ios::fixed, ios::floatfield);
    cout << d << ' ' << setprecision(2) << 3.14159 << endl;
    cout.setf(ios::scientific, ios::floatfield);
    cout << 1234.5 << endl;
    cout.setf(0, ios::floatfield);
    cout << setprecision(6);
    cout << "[" << setw(6) << i << "][" << setw(6) << setfill('0') << i << "]" << setfill(' ') << endl;
    cout.setf(ios::left, ios::adjustfield);
    cout << "[" << setw(6) << i << "][" << setw(8) << "ab" << "]" << endl;
    cout.setf(ios::right, ios::adjustfield);
    cout << "[" << setw(8) << "ab" << "]" << endl;
    cout << hex << 255 << ' ' << setiosflags(ios::showbase | ios::uppercase) << 255 << ' ' << resetiosflags(ios::showbase | ios::uppercase) << dec << 255 << endl;
    cout << oct << 64 << dec << ' ' << setbase(16) << 4096 << setbase(10) << endl;
    cout.setf(ios::showpos);
    cout << 5 << ' ' << -5 << ' ' << 1.5 << endl;
    cout.unsetf(ios::showpos);
    Point p = {3, 4};
    cout << "point " << p << endl;

    // file streams
    {
        ofstream out("TEST.TXT");
        out << "line one" << endl << 123 << ' ' << 4.5 << endl << "last line" << endl;
    }
    {
        ifstream in("TEST.TXT");
        char buf[80];
        int n; double x;
        in.getline(buf, sizeof buf);
        in >> n >> x;
        in.ignore(80, '\n');
        cout << "read: '" << buf << "' " << n << ' ' << x << endl;
        in.getline(buf, sizeof buf);
        cout << "then: '" << buf << "'" << endl;
        in.getline(buf, sizeof buf);
        cout << "eof " << (in.eof() ? 1 : 0) << " fail " << (in.fail() ? 1 : 0) << endl;
    }
    {
        ifstream none("NOFILE.XYZ");
        cout << "missing: " << (!none ? "fail" : "ok") << endl;
    }
    // string streams
    {
        char buf[100];
        ostrstream os(buf, sizeof buf);
        os << "x=" << 10 << " y=" << 2.5 << ends;
        cout << buf << endl;
        istrstream is("12 34 hello 5.25");
        int a, b; char w[20]; double z;
        is >> a >> b >> w >> z;
        cout << a + b << ' ' << w << ' ' << z << endl;
        Point q;
        istrstream ps("7 8");
        ps >> q;
        cout << q << endl;
        ostrstream dyn;
        for (int k = 0; k < 5; k++) dyn << k << ',';
        dyn << ends;
        char *str = dyn.str();
        cout << str << endl;
        delete[] str;
    }
    printf("printf after cout\n");
    cout << "cout after printf" << endl;
    remove("TEST.TXT");
    return 0;
}
