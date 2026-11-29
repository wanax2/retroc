/* strstrea.h - RetroC (Turbo C++ / Borland C++ compatible string streams) */
#ifndef __STRSTREA_H
#define __STRSTREA_H
#include <_defs.h>
#include <iostream.h>

class strstreambuf : public streambuf {
    char *buf;
    int size;        // allocated size
    int pend;        // end of the written data
    int pput;        // put position
    int pget;        // get position
    int dynamic;     // grows on demand
    int frozen;
    int fixedEnd;    // read-only buffer of known length
public:
    strstreambuf();
    strstreambuf(int n);
    strstreambuf(char *s, int n, char *pstart = 0);
    strstreambuf(unsigned char *s, int n, unsigned char *pstart = 0);
    ~strstreambuf();
    void freeze(int n = 1) { frozen = n; }
    char *str();
    int pcount() const { return pput; }
    int overflow(int c = EOF);
    int underflow();
    int uflow();
    int pbackfail(int c);
    streampos seekoff(streamoff off, int dir, int mode);
};

class strstreambase : virtual public ios {
public:
    strstreambuf *rdbuf() { return &buf; }
protected:
    strstreambase();
    strstreambase(char *s, int n, char *start);
    ~strstreambase();
    strstreambuf buf;
};

class istrstream : public strstreambase, public istream {
public:
    istrstream(char *s);
    istrstream(char *s, int n);
    istrstream(const char *s);
    istrstream(const char *s, int n);
};

class ostrstream : public strstreambase, public ostream {
public:
    ostrstream();
    ostrstream(char *s, int n, int mode = ios::out);
    ~ostrstream();
    char *str() { return buf.str(); }
    int pcount() { return buf.pcount(); }
};

class strstream : public strstreambase, public iostream {
public:
    strstream();
    strstream(char *s, int n, int mode);
    char *str() { return buf.str(); }
};
#endif
