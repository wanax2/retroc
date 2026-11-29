// iostream.cpp - stream classes (Turbo C++ / Borland C++ compatible) on top of stdio
#include <iostream.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

// ------------------------------------------------------------------ streambuf
streambuf::streambuf() {}
streambuf::~streambuf() {}
int streambuf::overflow(int c) { (void)c; return EOF; }
int streambuf::underflow() { return EOF; }
int streambuf::uflow() { return EOF; }
int streambuf::pbackfail(int c) { (void)c; return EOF; }
int streambuf::sync() { return 0; }
streampos streambuf::seekoff(streamoff off, int dir, int mode) { (void)off; (void)dir; (void)mode; return EOF; }
streampos streambuf::seekpos(streampos pos, int mode) { return seekoff(pos, ios::beg, mode); }
int streambuf::xsputn(const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) if (overflow((unsigned char)s[i]) == EOF) break;
    return i;
}
int streambuf::sgetn(char *s, int n)
{
    int i, c;
    for (i = 0; i < n; i++) {
        c = uflow();
        if (c == EOF) break;
        s[i] = (char)c;
    }
    return i;
}

// stdio-based buffer used by cin/cout/cerr/clog (keeps printf and cout output in order)
class stdiobuf : public streambuf {
    FILE *fp;
public:
    stdiobuf(FILE *f) { fp = f; }
    int overflow(int c) { if (c == EOF) return 0; return fputc(c, fp) == EOF ? EOF : c; }
    int underflow() { int c = fgetc(fp); if (c != EOF) ungetc(c, fp); return c; }
    int uflow() { return fgetc(fp); }
    int pbackfail(int c) { return ungetc(c, fp); }
    int sync() { return fflush(fp); }
    int xsputn(const char *s, int n) { return (int)fwrite(s, 1, n, fp); }
    streampos seekoff(streamoff off, int dir, int mode) { (void)mode; if (fseek(fp, off, dir)) return EOF; return ftell(fp); }
};

// ------------------------------------------------------------------ ios
ios::ios() { bp = 0; state = 0; x_flags = skipws | dec; x_width = 0; x_precision = 6; x_fill = ' '; x_tie = 0; }
ios::ios(streambuf *sb) { bp = 0; x_tie = 0; init(sb); }
ios::~ios() {}
void ios::init(streambuf *sb)
{
    bp = sb;
    state = sb ? 0 : badbit;
    x_flags = skipws | dec;
    x_width = 0;
    x_precision = 6;
    x_fill = ' ';
}

ios &dec(ios &s) { s.setf(ios::dec, ios::basefield); return s; }
ios &hex(ios &s) { s.setf(ios::hex, ios::basefield); return s; }
ios &oct(ios &s) { s.setf(ios::oct, ios::basefield); return s; }

// ------------------------------------------------------------------ formatting
int __ios_fmtint(char *buf, unsigned long v, int neg, long flags)
{
    char tmp[40];
    int n = 0, k = 0, base = 10;
    const char *digits = (flags & ios::uppercase) ? "0123456789ABCDEF" : "0123456789abcdef";
    if (flags & ios::hex) base = 16;
    else if (flags & ios::oct) base = 8;
    if (base != 10) neg = 0;
    do { tmp[n++] = digits[v % base]; v /= base; } while (v);
    if (neg) buf[k++] = '-';
    else if ((flags & ios::showpos) && base == 10) buf[k++] = '+';
    if ((flags & ios::showbase) && base == 16) { buf[k++] = '0'; buf[k++] = (flags & ios::uppercase) ? 'X' : 'x'; }
    if ((flags & ios::showbase) && base == 8 && tmp[n - 1] != '0') buf[k++] = '0';
    while (n) buf[k++] = tmp[--n];
    buf[k] = 0;
    return k;
}

int __ios_fmtdbl(char *buf, double v, long flags, int prec)
{
    char fmt[16];
    int k = 0;
    fmt[k++] = '%';
    if (flags & ios::showpos) fmt[k++] = '+';
    if (flags & ios::showpoint) fmt[k++] = '#';
    fmt[k++] = '.';
    fmt[k++] = '*';
    if ((flags & ios::floatfield) == ios::fixed) fmt[k++] = 'f';
    else if ((flags & ios::floatfield) == ios::scientific) fmt[k++] = (flags & ios::uppercase) ? 'E' : 'e';
    else fmt[k++] = (flags & ios::uppercase) ? 'G' : 'g';
    fmt[k] = 0;
    if (prec <= 0 && (flags & ios::floatfield) == 0) prec = 6;
    if (prec < 0) prec = 6;
    return sprintf(buf, fmt, prec, v);
}

// ------------------------------------------------------------------ ostream
ostream::ostream() {}
ostream::ostream(streambuf *sb) { init(sb); }
ostream::~ostream() { flush(); }

int ostream::opfx()
{
    if (fail()) return 0;
    if (x_tie) x_tie->flush();
    return 1;
}
void ostream::osfx()
{
    x_width = 0;
    if (x_flags & unitbuf) flush();
}

ostream &ostream::flush()
{
    if (bp && bp->sync() == EOF) setstate(badbit);
    return *this;
}
ostream &ostream::put(char c)
{
    if (!opfx()) return *this;
    if (bp->sputc((unsigned char)c) == EOF) setstate(badbit);
    osfx();
    return *this;
}
ostream &ostream::write(const char *s, int n)
{
    if (!opfx()) return *this;
    if (bp->sputn(s, n) != n) setstate(badbit);
    osfx();
    return *this;
}
ostream &ostream::seekp(streampos p)
{
    if (bp->seekpos(p, ios::out) == EOF) setstate(failbit);
    return *this;
}
ostream &ostream::seekp(streamoff o, seek_dir d)
{
    if (bp->seekoff(o, d, ios::out) == EOF) setstate(failbit);
    return *this;
}
streampos ostream::tellp() { return bp->seekoff(0, ios::cur, ios::out); }

// write s with padding to the field width; prefix (sign, base) goes before internal padding
void ostream::outstr(const char *s, const char *prefix)
{
    int len = strlen(s), plen = prefix ? strlen(prefix) : 0;
    int pad = x_width - len - plen;
    long adj = x_flags & adjustfield;
    int i;
    if (!opfx()) return;
    if (pad > 0 && adj != left && adj != internal) for (i = 0; i < pad; i++) bp->sputc((unsigned char)x_fill);
    if (plen) bp->sputn(prefix, plen);
    if (pad > 0 && adj == internal) for (i = 0; i < pad; i++) bp->sputc((unsigned char)x_fill);
    bp->sputn(s, len);
    if (pad > 0 && adj == left) for (i = 0; i < pad; i++) bp->sputc((unsigned char)x_fill);
    osfx();
}

// split a formatted number into sign/base prefix and digits (for internal adjustment)
static void splitnum(char *buf, char *prefix)
{
    int k = 0;
    if (buf[0] == '-' || buf[0] == '+') prefix[k++] = buf[0];
    if (buf[k] == '0' && (buf[k + 1] == 'x' || buf[k + 1] == 'X')) { prefix[k] = buf[k]; prefix[k + 1] = buf[k + 1]; k += 2; }
    prefix[k] = 0;
    memmove(buf, buf + k, strlen(buf + k) + 1);
}

ostream &ostream::operator<<(char c)
{
    char s[2];
    s[0] = c; s[1] = 0;
    if (c == 0) { put(c); return *this; }
    outstr(s, 0);
    return *this;
}
ostream &ostream::operator<<(long n)
{
    char buf[48], pre[4];
    unsigned long v = n < 0 && !(x_flags & (hex | oct)) ? (unsigned long)-n : (unsigned long)n;
    __ios_fmtint(buf, v, n < 0, x_flags);
    splitnum(buf, pre);
    outstr(buf, pre);
    return *this;
}
ostream &ostream::operator<<(unsigned long n)
{
    char buf[48], pre[4];
    __ios_fmtint(buf, n, 0, x_flags);
    splitnum(buf, pre);
    outstr(buf, pre);
    return *this;
}
#if defined(__WIN64__)
ostream &ostream::operator<<(long long n)
{
    char buf[48], pre[4], tmp[32];
    unsigned long long v = n < 0 && !(x_flags & (hex | oct)) ? (unsigned long long)-n : (unsigned long long)n;
    int k = 0, base = (x_flags & hex) ? 16 : (x_flags & oct) ? 8 : 10;
    const char *dg = (x_flags & uppercase) ? "0123456789ABCDEF" : "0123456789abcdef";
    do { tmp[k++] = dg[(int)(v % base)]; v /= base; } while (v);
    int j = 0;
    if (n < 0 && base == 10) buf[j++] = '-';
    else if ((x_flags & showpos) && base == 10) buf[j++] = '+';
    if ((x_flags & showbase) && base == 16) { buf[j++] = '0'; buf[j++] = (x_flags & uppercase) ? 'X' : 'x'; }
    while (k) buf[j++] = tmp[--k];
    buf[j] = 0;
    splitnum(buf, pre);
    outstr(buf, pre);
    return *this;
}
ostream &ostream::operator<<(unsigned long long n)
{
    char buf[48], pre[4], tmp[32];
    int k = 0, base = (x_flags & hex) ? 16 : (x_flags & oct) ? 8 : 10;
    const char *dg = (x_flags & uppercase) ? "0123456789ABCDEF" : "0123456789abcdef";
    do { tmp[k++] = dg[(int)(n % base)]; n /= base; } while (n);
    int j = 0;
    if ((x_flags & showbase) && base == 16) { buf[j++] = '0'; buf[j++] = (x_flags & uppercase) ? 'X' : 'x'; }
    while (k) buf[j++] = tmp[--k];
    buf[j] = 0;
    splitnum(buf, pre);
    outstr(buf, pre);
    return *this;
}
istream &istream::operator>>(long long &n) { long v; if (ipfx()) { *this >> v; if (!fail()) n = v; } return *this; }
istream &istream::operator>>(unsigned long long &n) { unsigned long v; if (ipfx()) { *this >> v; if (!fail()) n = v; } return *this; }
#endif
ostream &ostream::operator<<(double d)
{
    char buf[340], pre[4];
    __ios_fmtdbl(buf, d, x_flags, x_precision);
    splitnum(buf, pre);
    outstr(buf, pre);
    return *this;
}
ostream &ostream::operator<<(const char *s)
{
    outstr(s ? s : "(null)", 0);
    return *this;
}
ostream &ostream::operator<<(void *p)
{
    char buf[48];
    unsigned long long v = (unsigned long long)p;
    char *q = buf + sizeof(buf) - 1;
    *q = 0;
    do { *--q = "0123456789abcdef"[(int)(v & 15)]; v >>= 4; } while (v);
    *--q = 'x'; *--q = '0';
    outstr(q, 0);
    return *this;
}
ostream &ostream::operator<<(streambuf *sb)
{
    int c;
    if (!opfx()) return *this;
    while ((c = sb->sbumpc()) != EOF) bp->sputc(c);
    osfx();
    return *this;
}

ostream &endl(ostream &s) { s.put('\n'); s.flush(); return s; }
ostream &ends(ostream &s) { s.put('\0'); return s; }
ostream &flush(ostream &s) { s.flush(); return s; }

// ------------------------------------------------------------------ istream
istream::istream() { x_gcount = 0; }
istream::istream(streambuf *sb) { init(sb); x_gcount = 0; }
istream::~istream() {}

int istream::ipfx(int need)
{
    if (fail()) return 0;
    if (x_tie) x_tie->flush();
    if (need == 0 && (x_flags & skipws)) {
        int c;
        while ((c = bp->sgetc()) != EOF && isspace(c)) bp->sbumpc();
        if (c == EOF) { setstate(eofbit | failbit); return 0; }
    }
    return 1;
}

int istream::get()
{
    int c;
    x_gcount = 0;
    if (!ipfx(1)) return EOF;
    c = bp->sbumpc();
    if (c == EOF) setstate(eofbit | failbit);
    else x_gcount = 1;
    return c;
}
istream &istream::get(char &ch)
{
    int c = get();
    if (c != EOF) ch = (char)c;
    return *this;
}
istream &istream::get(char *s, int n, char delim)
{
    int c, k = 0;
    x_gcount = 0;
    if (!ipfx(1)) { if (n > 0) s[0] = 0; return *this; }
    while (k < n - 1) {
        c = bp->sgetc();
        if (c == EOF) { setstate(eofbit); break; }
        if (c == (unsigned char)delim) break;
        s[k++] = (char)c;
        bp->sbumpc();
    }
    if (n > 0) s[k] = 0;
    x_gcount = k;
    if (k == 0 && (state & eofbit)) setstate(failbit);
    return *this;
}
istream &istream::get(streambuf &sb, char delim)
{
    int c;
    x_gcount = 0;
    if (!ipfx(1)) return *this;
    while ((c = bp->sgetc()) != EOF && c != (unsigned char)delim) { sb.sputc(c); bp->sbumpc(); x_gcount++; }
    if (c == EOF) setstate(eofbit);
    return *this;
}
istream &istream::getline(char *s, int n, char delim)
{
    int c, k = 0;
    x_gcount = 0;
    if (!ipfx(1)) { if (n > 0) s[0] = 0; return *this; }
    while (k < n - 1) {
        c = bp->sbumpc();
        if (c == EOF) { setstate(eofbit); if (k == 0) setstate(failbit); break; }
        x_gcount++;
        if (c == (unsigned char)delim) break;
        s[k++] = (char)c;
    }
    if (n > 0) s[k] = 0;
    return *this;
}
istream &istream::read(char *s, int n)
{
    x_gcount = 0;
    if (!ipfx(1)) return *this;
    x_gcount = bp->sgetn(s, n);
    if (x_gcount < n) setstate(eofbit | failbit);
    return *this;
}
istream &istream::ignore(int n, int delim)
{
    int c;
    x_gcount = 0;
    if (!ipfx(1)) return *this;
    while (n-- > 0) {
        c = bp->sbumpc();
        if (c == EOF) { setstate(eofbit); break; }
        x_gcount++;
        if (c == delim) break;
    }
    return *this;
}
istream &istream::putback(char c)
{
    if (!fail() && bp->sputbackc(c) == EOF) setstate(badbit);
    return *this;
}
int istream::peek()
{
    int c;
    if (!ipfx(1)) return EOF;
    c = bp->sgetc();
    if (c == EOF) setstate(eofbit);
    return c;
}
istream &istream::seekg(streampos p)
{
    clear(state & ~eofbit);
    if (bp->seekpos(p, ios::in) == EOF) setstate(failbit);
    return *this;
}
istream &istream::seekg(streamoff o, seek_dir d)
{
    clear(state & ~eofbit);
    if (bp->seekoff(o, d, ios::in) == EOF) setstate(failbit);
    return *this;
}
streampos istream::tellg() { return bp->seekoff(0, ios::cur, ios::in); }

istream &istream::operator>>(char &c)
{
    int ch;
    if (!ipfx()) return *this;
    ch = bp->sbumpc();
    if (ch == EOF) setstate(eofbit | failbit);
    else c = (char)ch;
    return *this;
}
istream &istream::operator>>(char *s)
{
    int c, k = 0, max = x_width > 0 ? x_width - 1 : 32767;
    if (!ipfx()) { return *this; }
    while (k < max) {
        c = bp->sgetc();
        if (c == EOF) { setstate(eofbit); break; }
        if (isspace(c)) break;
        s[k++] = (char)c;
        bp->sbumpc();
    }
    s[k] = 0;
    x_width = 0;
    if (k == 0) setstate(failbit);
    return *this;
}

// read an integer in the stream's base
int istream::getnum(unsigned long &v, int &neg)
{
    int c, base = 10, digits = 0;
    v = 0;
    neg = 0;
    if (!ipfx()) return 0;
    c = bp->sgetc();
    if (c == '-' || c == '+') { neg = c == '-'; bp->sbumpc(); c = bp->sgetc(); }
    if (x_flags & hex) base = 16;
    else if (x_flags & oct) base = 8;
    else if (!(x_flags & dec)) {
        base = 10;
        if (c == '0') {
            bp->sbumpc(); digits = 1;
            c = bp->sgetc();
            if (c == 'x' || c == 'X') { base = 16; bp->sbumpc(); c = bp->sgetc(); digits = 0; }
            else base = 8;
        }
    }
    if (base == 16 && c == '0') {
        bp->sbumpc(); digits = 1; c = bp->sgetc();
        if (c == 'x' || c == 'X') { bp->sbumpc(); c = bp->sgetc(); digits = 0; }
    }
    for (;;) {
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        if (d >= base) break;
        v = v * base + d;
        digits++;
        bp->sbumpc();
        c = bp->sgetc();
    }
    if (c == EOF) setstate(eofbit);
    if (!digits) { setstate(failbit); return 0; }
    return 1;
}
istream &istream::operator>>(long &n)
{
    unsigned long v; int neg;
    if (getnum(v, neg)) n = neg ? -(long)v : (long)v;
    return *this;
}
istream &istream::operator>>(unsigned long &n)
{
    unsigned long v; int neg;
    if (getnum(v, neg)) n = neg ? (unsigned long)-(long)v : v;
    return *this;
}
istream &istream::operator>>(int &n) { long v; if (ipfx()) { *this >> v; if (!fail()) n = (int)v; } return *this; }
istream &istream::operator>>(unsigned int &n) { unsigned long v; if (ipfx()) { *this >> v; if (!fail()) n = (unsigned int)v; } return *this; }
istream &istream::operator>>(short &n) { long v; if (ipfx()) { *this >> v; if (!fail()) n = (short)v; } return *this; }
istream &istream::operator>>(unsigned short &n) { unsigned long v; if (ipfx()) { *this >> v; if (!fail()) n = (unsigned short)v; } return *this; }

int istream::getdbl(double &d)
{
    char buf[80];
    int k = 0, c, digits = 0;
    if (!ipfx()) return 0;
    c = bp->sgetc();
    if (c == '-' || c == '+') { buf[k++] = (char)c; bp->sbumpc(); c = bp->sgetc(); }
    while (c >= '0' && c <= '9' && k < 70) { buf[k++] = (char)c; digits++; bp->sbumpc(); c = bp->sgetc(); }
    if (c == '.') {
        buf[k++] = '.'; bp->sbumpc(); c = bp->sgetc();
        while (c >= '0' && c <= '9' && k < 70) { buf[k++] = (char)c; digits++; bp->sbumpc(); c = bp->sgetc(); }
    }
    if (digits && (c == 'e' || c == 'E')) {
        buf[k++] = (char)c; bp->sbumpc(); c = bp->sgetc();
        if (c == '-' || c == '+') { buf[k++] = (char)c; bp->sbumpc(); c = bp->sgetc(); }
        while (c >= '0' && c <= '9' && k < 78) { buf[k++] = (char)c; bp->sbumpc(); c = bp->sgetc(); }
    }
    buf[k] = 0;
    if (c == EOF) setstate(eofbit);
    if (!digits) { setstate(failbit); return 0; }
    d = strtod(buf, 0);
    return 1;
}
istream &istream::operator>>(double &d) { double v; if (getdbl(v)) d = v; return *this; }
istream &istream::operator>>(float &f) { double v; if (getdbl(v)) f = (float)v; return *this; }
istream &istream::operator>>(long double &d) { double v; if (getdbl(v)) d = v; return *this; }
istream &istream::operator>>(streambuf *sb)
{
    int c;
    if (!ipfx(1)) return *this;
    while ((c = bp->sbumpc()) != EOF) sb->sputc(c);
    setstate(eofbit);
    return *this;
}

istream &ws(istream &s)
{
    int c;
    streambuf *b = s.rdbuf();
    while ((c = b->sgetc()) != EOF && isspace(c)) b->sbumpc();
    if (c == EOF) s.clear(s.rdstate() | ios::eofbit);
    return s;
}

// ------------------------------------------------------------------ iostream
iostream::iostream() {}
iostream::iostream(streambuf *sb) { init(sb); }
iostream::~iostream() {}

// ------------------------------------------------------------------ standard streams
static stdiobuf __stdinbuf(stdin);
static stdiobuf __stdoutbuf(stdout);
static stdiobuf __stderrbuf(stderr);
istream_withassign cin(&__stdinbuf);
ostream_withassign cout(&__stdoutbuf);
ostream_withassign cerr(&__stderrbuf);
ostream_withassign clog(&__stderrbuf);

// cin is tied to cout; cerr is unit buffered
static struct __iosinit {
    __iosinit() { cin.tie(&cout); cerr.tie(&cout); cerr.setf(ios::unitbuf); }
} __iosinit_obj;
