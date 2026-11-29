/* iostream.h - RetroC (Turbo C++ / Borland C++ compatible stream classes) */
#ifndef __IOSTREAM_H
#define __IOSTREAM_H
#include <_defs.h>

#ifndef EOF
#define EOF (-1)
#endif
#ifndef NULL
#if defined(__WIN64__)
#define NULL 0LL
#elif defined(__TINY__) || defined(__SMALL__) || defined(__MEDIUM__)
#define NULL 0
#else
#define NULL 0L
#endif
#endif

typedef long streampos;
typedef long streamoff;

class ostream;
class istream;

class streambuf {
public:
    streambuf();
    virtual ~streambuf();
    virtual int overflow(int c = EOF);      // write one character
    virtual int underflow();                // next character (not consumed) or EOF
    virtual int uflow();                    // next character, consumed
    virtual int pbackfail(int c);
    virtual int sync();
    virtual streampos seekoff(streamoff off, int dir, int mode);
    virtual streampos seekpos(streampos pos, int mode);
    virtual int xsputn(const char *s, int n);
    int sputc(int c) { return overflow(c); }
    int sgetc() { return underflow(); }
    int sbumpc() { return uflow(); }
    int snextc() { if (uflow() == EOF) return EOF; return underflow(); }
    void stossc() { uflow(); }
    int sputn(const char *s, int n) { return xsputn(s, n); }
    int sgetn(char *s, int n);
    int sputbackc(char c) { return pbackfail((unsigned char)c); }
    int in_avail() { return underflow() == EOF ? 0 : 1; }
};

class ios {
public:
    enum io_state { goodbit = 0, eofbit = 1, failbit = 2, badbit = 4, hardfail = 0x80 };
    enum open_mode { in = 0x01, out = 0x02, ate = 0x04, app = 0x08, trunc = 0x10,
                     nocreate = 0x20, noreplace = 0x40, binary = 0x80 };
    enum seek_dir { beg = 0, cur = 1, end = 2 };
    enum {
        skipws = 0x0001, left = 0x0002, right = 0x0004, internal = 0x0008,
        dec = 0x0010, oct = 0x0020, hex = 0x0040, showbase = 0x0080,
        showpoint = 0x0100, uppercase = 0x0200, showpos = 0x0400,
        scientific = 0x0800, fixed = 0x1000, unitbuf = 0x2000, stdio = 0x4000
    };
    enum { basefield = 0x0070, adjustfield = 0x000E, floatfield = 0x1800 };

    ios(streambuf *sb);
    virtual ~ios();

    int rdstate() const { return state; }
    int eof() const { return state & eofbit; }
    int fail() const { return state & (failbit | badbit | hardfail); }
    int bad() const { return state & (badbit | hardfail); }
    int good() const { return state == 0; }
    void clear(int i = 0) { state = i; }
    operator void *() { return fail() ? (void *)0 : (void *)this; }
    int operator!() { return fail(); }

    long flags() const { return x_flags; }
    long flags(long f) { long o = x_flags; x_flags = f; return o; }
    long setf(long f) { long o = x_flags; x_flags |= f; return o; }
    long setf(long f, long field) { long o = x_flags; x_flags = (x_flags & ~field) | (f & field); return o; }
    long unsetf(long f) { long o = x_flags; x_flags &= ~f; return o; }
    int width() const { return x_width; }
    int width(int w) { int o = x_width; x_width = w; return o; }
    char fill() const { return x_fill; }
    char fill(char c) { char o = x_fill; x_fill = c; return o; }
    int precision() const { return x_precision; }
    int precision(int p) { int o = x_precision; x_precision = p; return o; }
    streambuf *rdbuf() { return bp; }
    ostream *tie() { return x_tie; }
    ostream *tie(ostream *t) { ostream *o = x_tie; x_tie = t; return o; }
    static void sync_with_stdio() {}

protected:
    ios();
    void init(streambuf *sb);
    void setstate(int b) { state |= b; }
    streambuf *bp;
    int state;
    long x_flags;
    int x_width;
    int x_precision;
    char x_fill;
    ostream *x_tie;
};

// formatting helpers shared by the stream classes
int __ios_fmtint(char *buf, unsigned long v, int neg, long flags);
int __ios_fmtdbl(char *buf, double v, long flags, int prec);

class ostream : virtual public ios {
public:
    ostream(streambuf *sb);
    virtual ~ostream();
    ostream &flush();
    ostream &put(char c);
    ostream &write(const char *s, int n);
    ostream &write(const unsigned char *s, int n) { return write((const char *)s, n); }
    ostream &write(const signed char *s, int n) { return write((const char *)s, n); }
    ostream &seekp(streampos p);
    ostream &seekp(streamoff o, seek_dir d);
    streampos tellp();
    int opfx();
    void osfx();

    ostream &operator<<(char c);
    ostream &operator<<(signed char c) { return *this << (char)c; }
    ostream &operator<<(unsigned char c) { return *this << (char)c; }
    ostream &operator<<(short n) { return *this << (long)n; }
    ostream &operator<<(unsigned short n) { return *this << (unsigned long)n; }
    ostream &operator<<(int n) { return *this << (long)n; }
    ostream &operator<<(unsigned int n) { return *this << (unsigned long)n; }
    ostream &operator<<(long n);
    ostream &operator<<(unsigned long n);
#if defined(__WIN64__)
    ostream &operator<<(long long n);
    ostream &operator<<(unsigned long long n);
#endif
    ostream &operator<<(float f) { return *this << (double)f; }
    ostream &operator<<(double d);
    ostream &operator<<(long double d) { return *this << (double)d; }
    ostream &operator<<(const char *s);
    ostream &operator<<(const signed char *s) { return *this << (const char *)s; }
    ostream &operator<<(const unsigned char *s) { return *this << (const char *)s; }
    ostream &operator<<(void *p);
    ostream &operator<<(streambuf *sb);
    ostream &operator<<(ostream &(*f)(ostream &)) { return (*f)(*this); }
    ostream &operator<<(ios &(*f)(ios &)) { (*f)(*this); return *this; }

    void outstr(const char *s, const char *prefix);
protected:
    ostream();
};

class istream : virtual public ios {
public:
    istream(streambuf *sb);
    virtual ~istream();
    int ipfx(int need = 0);
    void isfx() {}
    int get();
    istream &get(char &c);
    istream &get(unsigned char &c) { return get((char &)c); }
    istream &get(signed char &c) { return get((char &)c); }
    istream &get(char *s, int n, char delim = '\n');
    istream &get(unsigned char *s, int n, char delim = '\n') { return get((char *)s, n, delim); }
    istream &get(streambuf &sb, char delim = '\n');
    istream &getline(char *s, int n, char delim = '\n');
    istream &getline(unsigned char *s, int n, char delim = '\n') { return getline((char *)s, n, delim); }
    istream &read(char *s, int n);
    istream &read(unsigned char *s, int n) { return read((char *)s, n); }
    istream &read(signed char *s, int n) { return read((char *)s, n); }
    istream &ignore(int n = 1, int delim = EOF);
    istream &putback(char c);
    int peek();
    int gcount() const { return x_gcount; }
    istream &seekg(streampos p);
    istream &seekg(streamoff o, seek_dir d);
    streampos tellg();
    int sync() { return bp ? bp->sync() : EOF; }

    istream &operator>>(char &c);
    istream &operator>>(signed char &c) { return *this >> (char &)c; }
    istream &operator>>(unsigned char &c) { return *this >> (char &)c; }
    istream &operator>>(char *s);
    istream &operator>>(signed char *s) { return *this >> (char *)s; }
    istream &operator>>(unsigned char *s) { return *this >> (char *)s; }
    istream &operator>>(short &n);
    istream &operator>>(unsigned short &n);
    istream &operator>>(int &n);
    istream &operator>>(unsigned int &n);
    istream &operator>>(long &n);
    istream &operator>>(unsigned long &n);
#if defined(__WIN64__)
    istream &operator>>(long long &n);
    istream &operator>>(unsigned long long &n);
#endif
    istream &operator>>(float &f);
    istream &operator>>(double &d);
    istream &operator>>(long double &d);
    istream &operator>>(streambuf *sb);
    istream &operator>>(istream &(*f)(istream &)) { return (*f)(*this); }
    istream &operator>>(ios &(*f)(ios &)) { (*f)(*this); return *this; }
protected:
    istream();
    int getnum(unsigned long &v, int &neg);
    int getdbl(double &d);
    int x_gcount;
};

class iostream : public istream, public ostream {
public:
    iostream(streambuf *sb);
    virtual ~iostream();
protected:
    iostream();
};

class istream_withassign : public istream {
public:
    istream_withassign() {}
    istream_withassign(streambuf *sb) { init(sb); }
    istream_withassign &operator=(istream &s) { init(s.rdbuf()); return *this; }
    istream_withassign &operator=(streambuf *sb) { init(sb); return *this; }
};
class ostream_withassign : public ostream {
public:
    ostream_withassign() {}
    ostream_withassign(streambuf *sb) { init(sb); }
    ostream_withassign &operator=(ostream &s) { init(s.rdbuf()); return *this; }
    ostream_withassign &operator=(streambuf *sb) { init(sb); return *this; }
};
class iostream_withassign : public iostream {
public:
    iostream_withassign() {}
    iostream_withassign &operator=(streambuf *sb) { init(sb); return *this; }
};

extern istream_withassign cin;
extern ostream_withassign cout;
extern ostream_withassign cerr;
extern ostream_withassign clog;

// manipulators
ios &dec(ios &s);
ios &hex(ios &s);
ios &oct(ios &s);
istream &ws(istream &s);
ostream &endl(ostream &s);
ostream &ends(ostream &s);
ostream &flush(ostream &s);

#endif
