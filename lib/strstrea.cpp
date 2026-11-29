// strstrea.cpp - string streams
#include <strstrea.h>
#include <string.h>
#include <stdlib.h>

strstreambuf::strstreambuf() { buf = 0; size = 0; pend = pput = pget = 0; dynamic = 1; frozen = 0; fixedEnd = 0; }
strstreambuf::strstreambuf(int n)
{
    buf = n > 0 ? (char *)malloc(n) : 0;
    size = buf ? n : 0;
    pend = pput = pget = 0; dynamic = 1; frozen = 0; fixedEnd = 0;
}
strstreambuf::strstreambuf(char *s, int n, char *pstart)
{
    buf = s;
    if (n == 0) n = strlen(s);
    else if (n < 0) n = 0x7FFF;
    size = n;
    dynamic = 0; frozen = 0;
    pget = 0;
    if (pstart) { pput = (int)(pstart - s); pend = pput; fixedEnd = 0; }
    else { pput = 0; pend = n; fixedEnd = 1; }
}
strstreambuf::strstreambuf(unsigned char *s, int n, unsigned char *pstart)
{
    buf = (char *)s;
    if (n == 0) n = strlen((char *)s);
    else if (n < 0) n = 0x7FFF;
    size = n;
    dynamic = 0; frozen = 0;
    pget = 0;
    if (pstart) { pput = (int)(pstart - s); pend = pput; fixedEnd = 0; }
    else { pput = 0; pend = n; fixedEnd = 1; }
}
strstreambuf::~strstreambuf() { if (dynamic && !frozen && buf) free(buf); }

char *strstreambuf::str()
{
    frozen = 1;
    return buf;
}
int strstreambuf::overflow(int c)
{
    if (c == EOF) return 0;
    if (pput >= size) {
        if (!dynamic || frozen) return EOF;
        int ns = size ? size * 2 : 64;
        char *nb = (char *)realloc(buf, ns);
        if (!nb) return EOF;
        buf = nb;
        size = ns;
    }
    buf[pput++] = (char)c;
    if (pput > pend) pend = pput;
    return (unsigned char)c;
}
int strstreambuf::underflow()
{
    int end = fixedEnd ? pend : pput > pend ? pput : pend;
    if (pget >= end) return EOF;
    if (fixedEnd && buf[pget] == 0 && end == 0x7FFF) return EOF;
    return (unsigned char)buf[pget];
}
int strstreambuf::uflow()
{
    int c = underflow();
    if (c != EOF) pget++;
    return c;
}
int strstreambuf::pbackfail(int c)
{
    if (pget == 0) return EOF;
    pget--;
    if (c != EOF && buf[pget] != (char)c) { if (dynamic || !fixedEnd) buf[pget] = (char)c; }
    return c;
}
streampos strstreambuf::seekoff(streamoff off, int dir, int mode)
{
    int base, np;
    if (mode & ios::in) {
        base = dir == ios::beg ? 0 : dir == ios::cur ? pget : pend;
        np = base + (int)off;
        if (np < 0 || np > pend) return EOF;
        pget = np;
        return np;
    }
    base = dir == ios::beg ? 0 : dir == ios::cur ? pput : pend;
    np = base + (int)off;
    if (np < 0 || np > size) return EOF;
    pput = np;
    return np;
}

strstreambase::strstreambase() { init(&buf); }
strstreambase::strstreambase(char *s, int n, char *start) : buf(s, n, start) { init(&buf); }
strstreambase::~strstreambase() {}

istrstream::istrstream(char *s) : strstreambase(s, 0, 0) {}
istrstream::istrstream(char *s, int n) : strstreambase(s, n, 0) {}
istrstream::istrstream(const char *s) : strstreambase((char *)s, 0, 0) {}
istrstream::istrstream(const char *s, int n) : strstreambase((char *)s, n, 0) {}

ostrstream::ostrstream() {}
ostrstream::ostrstream(char *s, int n, int mode)
    : strstreambase(s, n, (mode & (ios::app | ios::ate)) ? s + strlen(s) : s) {}
ostrstream::~ostrstream() {}

strstream::strstream() {}
strstream::strstream(char *s, int n, int mode)
    : strstreambase(s, n, (mode & (ios::app | ios::ate)) ? s + strlen(s) : s) {}
