// fstream.cpp - file streams on stdio
#include <fstream.h>
#include <io.h>

filebuf::filebuf() { fp = 0; mode = 0; ownfp = 0; }
filebuf::filebuf(int fd) { fp = 0; mode = 0; ownfp = 0; attach(fd); }
filebuf::~filebuf() { close(); }
int filebuf::fd() const { return fp ? fileno(fp) : EOF; }

filebuf *filebuf::open(const char *name, int m, int prot)
{
    char fm[4];
    int k = 0;
    FILE *t;
    (void)prot;
    if (fp) return 0;
    if ((m & ios::nocreate) || (m & ios::noreplace)) {
        t = fopen(name, "rb");
        if (t) fclose(t);
        if ((m & ios::nocreate) && !t) return 0;
        if ((m & ios::noreplace) && t) return 0;
    }
    if (m & ios::app) { fm[k++] = 'a'; if (m & ios::in) fm[k++] = '+'; }
    else if ((m & ios::in) && (m & ios::out)) {
        if (m & ios::trunc) { fm[k++] = 'w'; fm[k++] = '+'; }
        else {
            t = fopen(name, "rb");
            if (t) { fclose(t); fm[k++] = 'r'; } else fm[k++] = 'w';
            fm[k++] = '+';
        }
    }
    else if (m & ios::out) fm[k++] = 'w';
    else fm[k++] = 'r';
    if (m & ios::binary) fm[k++] = 'b';
    fm[k] = 0;
    fp = fopen(name, fm);
    if (!fp) return 0;
    if (m & ios::ate) fseek(fp, 0L, SEEK_END);
    mode = m;
    ownfp = 1;
    return this;
}
filebuf *filebuf::attach(int f)
{
    if (fp) return 0;
    fp = fdopen(f, "r+");
    ownfp = 1;
    return fp ? this : 0;
}
filebuf *filebuf::close()
{
    if (!fp) return 0;
    if (ownfp) fclose(fp); else fflush(fp);
    fp = 0;
    return this;
}
int filebuf::overflow(int c) { if (!fp) return EOF; if (c == EOF) return 0; return fputc(c, fp) == EOF ? EOF : c; }
int filebuf::underflow() { int c; if (!fp) return EOF; c = fgetc(fp); if (c != EOF) ungetc(c, fp); return c; }
int filebuf::uflow() { return fp ? fgetc(fp) : EOF; }
int filebuf::pbackfail(int c) { return fp ? ungetc(c, fp) : EOF; }
int filebuf::sync() { return fp ? fflush(fp) : EOF; }
int filebuf::xsputn(const char *s, int n) { return fp ? (int)fwrite(s, 1, n, fp) : 0; }
streampos filebuf::seekoff(streamoff off, int dir, int m)
{
    (void)m;
    if (!fp || fseek(fp, off, dir)) return EOF;
    return ftell(fp);
}

fstreambase::fstreambase() { init(&buf); }
fstreambase::fstreambase(const char *name, int mode, int prot)
{
    init(&buf);
    open(name, mode, prot);
}
fstreambase::~fstreambase() { buf.close(); }
void fstreambase::open(const char *name, int mode, int prot)
{
    if (buf.is_open()) { setstate(failbit); return; }
    if (!buf.open(name, mode, prot)) setstate(failbit);
    else clear();
}
void fstreambase::attach(int fd)
{
    if (!buf.attach(fd)) setstate(failbit);
}
void fstreambase::close()
{
    if (!buf.close()) setstate(failbit);
    else clear();
}
