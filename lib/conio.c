/* conio.c - console I/O through the video BIOS */
#include <conio.h>
#include <dos.h>
#include <string.h>

#if !defined(__WIN64__)

int directvideo = 1;
int _wscroll = 1;

static unsigned char _winl = 0, _wint = 0, _winr = 79, _winb = 24;
static unsigned char _attr = 0x07, _normattr = 0x07;
static unsigned char _cols = 80, _rows = 25, _mode = 3;
static int _inited;
static int _ungotch = -1;

static void _vinit(void)
{
    unsigned ax;
    if (_inited) return;
    _inited = 1;
    _AH = 0x0F;
    __int__(0x10);
    ax = _AX;
    _mode = ax & 0x7F;
    _cols = ax >> 8;
    if (_cols == 0) _cols = 80;
    _rows = *(unsigned char far *)MK_FP(0x40, 0x84);
    _rows = (_rows >= 24 && _rows < 60) ? _rows + 1 : 25;
    _winr = _cols - 1;
    _winb = _rows - 1;
}

static unsigned _getcur(void)
{
    unsigned dx;
    _BH = 0;
    _AH = 3;
    __int__(0x10);
    dx = _DX;
    return dx;
}

static void _setcur(int row, int col)
{
    _DH = row;
    _DL = col;
    _BH = 0;
    _AH = 2;
    __int__(0x10);
}

static void _scroll(int lines, int up, int top, int left, int bottom, int right)
{
    unsigned ax = (up ? 0x0600 : 0x0700) | (lines & 0xFF);
    _CH = top;
    _CL = left;
    _DH = bottom;
    _DL = right;
    _BH = _attr;
    _AX = ax;
    __int__(0x10);
}

int putch(int c)
{
    unsigned cur;
    int row, col;
    _vinit();
    cur = _getcur();
    row = cur >> 8;
    col = cur & 0xFF;
    switch (c) {
    case '\r': col = _winl; break;
    case '\n': row++; break;
    case '\b': if (col > _winl) col--; break;
    case 7:
        _AL = 7; _BH = 0; _AH = 0x0E; __int__(0x10);
        return c;
    default:
        _AL = c;
        _BL = _attr;
        _BH = 0;
        _CX = 1;
        _AH = 9;
        __int__(0x10);
        col++;
        break;
    }
    if (col > _winr) { col = _winl; row++; }
    if (row > _winb) {
        if (_wscroll) _scroll(1, 1, _wint, _winl, _winb, _winr);
        row = _winb;
    }
    _setcur(row, col);
    return c;
}

int cputs(const char *s)
{
    int c = 0;
    while (*s) c = putch(*s++);
    return c;
}

void gotoxy(int x, int y)
{
    int row, col;
    _vinit();
    row = _wint + y - 1;
    col = _winl + x - 1;
    if (row < _wint || row > _winb || col < _winl || col > _winr) return;
    _setcur(row, col);
}

int wherex(void) { _vinit(); return (_getcur() & 0xFF) - _winl + 1; }
int wherey(void) { _vinit(); return (_getcur() >> 8) - _wint + 1; }

void clrscr(void)
{
    _vinit();
    _scroll(0, 1, _wint, _winl, _winb, _winr);
    _setcur(_wint, _winl);
}

void clreol(void)
{
    unsigned cur;
    int col;
    _vinit();
    cur = _getcur();
    col = _winr - (cur & 0xFF) + 1;
    _CX = col;
    _AL = ' ';
    _BL = _attr;
    _BH = 0;
    _AH = 9;
    __int__(0x10);
}

void delline(void)
{
    int row;
    _vinit();
    row = _getcur() >> 8;
    _scroll(1, 1, row, _winl, _winb, _winr);
}

void insline(void)
{
    int row;
    _vinit();
    row = _getcur() >> 8;
    _scroll(1, 0, row, _winl, _winb, _winr);
}

void window(int left, int top, int right, int bottom)
{
    _vinit();
    left--; top--; right--; bottom--;
    if (left < 0 || top < 0 || right >= _cols || bottom >= _rows || left > right || top > bottom) return;
    _winl = left; _wint = top; _winr = right; _winb = bottom;
    _setcur(_wint, _winl);
}

void textcolor(int c) { _attr = (_attr & 0x70) | (c & 0x8F); }
void textbackground(int c) { _attr = (_attr & 0x8F) | ((c & 7) << 4); }
void textattr(int a) { _attr = a; }
void highvideo(void) { _attr |= 0x08; }
void lowvideo(void) { _attr &= ~0x08; }
void normvideo(void) { _attr = _normattr; }

void textmode(int mode)
{
    if (mode == LASTMODE) mode = _mode;
    if (mode == C4350) mode = 3;
    _AL = mode;
    _AH = 0;
    __int__(0x10);
    _inited = 0;
    _vinit();
    _winl = 0; _wint = 0;
    _attr = _normattr;
}

void _setcursortype(int t)
{
    unsigned shape = t == _NOCURSOR ? 0x2000 : t == _SOLIDCURSOR ? 0x0007 : 0x0607;
    _CX = shape;
    _AH = 1;
    __int__(0x10);
}

void gettextinfo(struct text_info *r)
{
    unsigned cur;
    _vinit();
    cur = _getcur();
    r->winleft = _winl + 1; r->wintop = _wint + 1; r->winright = _winr + 1; r->winbottom = _winb + 1;
    r->attribute = _attr; r->normattr = _normattr; r->currmode = _mode;
    r->screenheight = _rows; r->screenwidth = _cols;
    r->curx = (cur & 0xFF) - _winl + 1; r->cury = (cur >> 8) - _wint + 1;
}

static unsigned _vseg(void) { _vinit(); return _mode == 7 ? 0xB000 : 0xB800; }

int gettext(int left, int top, int right, int bottom, void *dest)
{
    unsigned seg = _vseg();
    int x, y;
    unsigned *d = (unsigned *)dest;
    for (y = top; y <= bottom; y++)
        for (x = left; x <= right; x++)
            *d++ = *(unsigned far *)MK_FP(seg, ((y - 1) * _cols + (x - 1)) * 2);
    return 1;
}

int puttext(int left, int top, int right, int bottom, void *src)
{
    unsigned seg = _vseg();
    int x, y;
    unsigned *s = (unsigned *)src;
    for (y = top; y <= bottom; y++)
        for (x = left; x <= right; x++)
            *(unsigned far *)MK_FP(seg, ((y - 1) * _cols + (x - 1)) * 2) = *s++;
    return 1;
}

int movetext(int left, int top, int right, int bottom, int dl, int dt)
{
    unsigned buf[80 * 50 / 4];
    int w = right - left + 1, h = bottom - top + 1;
    if (w * h > (int)(sizeof(buf) / sizeof(buf[0]))) return 0;
    gettext(left, top, right, bottom, buf);
    puttext(dl, dt, dl + w - 1, dt + h - 1, buf);
    return 1;
}

int getch(void)
{
    unsigned ax;
    if (_ungotch >= 0) { ax = _ungotch; _ungotch = -1; return ax; }
    _AH = 7;
    __int__(0x21);
    ax = _AX;
    return ax & 0xFF;
}

int getche(void)
{
    int c = getch();
    putch(c);
    return c;
}

int ungetch(int c)
{
    if (_ungotch >= 0) return -1;
    _ungotch = c & 0xFF;
    return c;
}

int kbhit(void)
{
    unsigned ax;
    if (_ungotch >= 0) return 1;
    _AH = 0x0B;
    __int__(0x21);
    ax = _AX;
    return (ax & 0xFF) != 0;
}

char *cgets(char *str)
{
    int max = (unsigned char)str[0], n = 0, c;
    char *p = str + 2;
    for (;;) {
        c = getch();
        if (c == '\r') break;
        if (c == '\b') { if (n > 0) { n--; p--; putch('\b'); putch(' '); putch('\b'); } continue; }
        if (c == 0) { getch(); continue; }
        if (n < max - 1) { *p++ = (char)c; n++; putch(c); }
    }
    *p = 0;
    str[1] = (char)n;
    return str + 2;
}

char *getpass(const char *prompt)
{
    static char buf[9];
    int n = 0, c;
    cputs(prompt);
    for (;;) {
        c = getch();
        if (c == '\r' || c == '\n') break;
        if (c == '\b') { if (n) n--; continue; }
        if (n < 8) buf[n++] = (char)c;
    }
    buf[n] = 0;
    putch('\r'); putch('\n');
    return buf;
}

#endif /* !__WIN64__ */
