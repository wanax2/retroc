/* fstream.h - RetroC (Turbo C++ / Borland C++ compatible file streams) */
#ifndef __FSTREAM_H
#define __FSTREAM_H
#include <_defs.h>
#include <iostream.h>
#include <stdio.h>

class filebuf : public streambuf {
    FILE *fp;
    int mode;
    int ownfp;
public:
    enum { openprot = 0x01A4 };
    filebuf();
    filebuf(int fd);
    ~filebuf();
    int is_open() const { return fp != 0; }
    int fd() const;
    filebuf *open(const char *name, int mode, int prot = openprot);
    filebuf *attach(int fd);
    filebuf *close();
    int overflow(int c = EOF);
    int underflow();
    int uflow();
    int pbackfail(int c);
    int sync();
    int xsputn(const char *s, int n);
    streampos seekoff(streamoff off, int dir, int mode);
};

class fstreambase : virtual public ios {
public:
    fstreambase();
    fstreambase(const char *name, int mode, int prot = filebuf::openprot);
    ~fstreambase();
    void open(const char *name, int mode, int prot = filebuf::openprot);
    void attach(int fd);
    void close();
    filebuf *rdbuf() { return &buf; }
protected:
    filebuf buf;
};

class ifstream : public fstreambase, public istream {
public:
    ifstream() {}
    ifstream(const char *name, int mode = ios::in, int prot = filebuf::openprot) : fstreambase(name, mode | ios::in, prot) {}
    void open(const char *name, int mode = ios::in, int prot = filebuf::openprot) { fstreambase::open(name, mode | ios::in, prot); }
    filebuf *rdbuf() { return &buf; }
};

class ofstream : public fstreambase, public ostream {
public:
    ofstream() {}
    ofstream(const char *name, int mode = ios::out, int prot = filebuf::openprot) : fstreambase(name, mode | ios::out, prot) {}
    ~ofstream() { flush(); }
    void open(const char *name, int mode = ios::out, int prot = filebuf::openprot) { fstreambase::open(name, mode | ios::out, prot); }
    filebuf *rdbuf() { return &buf; }
};

class fstream : public fstreambase, public iostream {
public:
    fstream() {}
    fstream(const char *name, int mode, int prot = filebuf::openprot) : fstreambase(name, mode, prot) {}
    ~fstream() { flush(); }
    void open(const char *name, int mode, int prot = filebuf::openprot) { fstreambase::open(name, mode, prot); }
    filebuf *rdbuf() { return &buf; }
};
#endif
