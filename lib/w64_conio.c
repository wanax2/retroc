/* w64_conio.c - Turbo C conio.h on the Windows console */
#include <conio.h>
#include <string.h>
#include <stdio.h>
#if defined(__WIN64__)
#include <_win64.h>

int directvideo = 1;
int _wscroll = 1;

static HANDLE _hout, _hin;
static int _cinit, _winl, _wint, _winr = 79, _winb = 24, _cols = 80, _rows = 25;
static int _attr = 7, _normattr = 7;
static int _ungotch = -1, _pendscan = -1;
static int _isconsole;

int __bgi_getkey(int wait);     /* graphics window keyboard (graphics.c), -1 if no window */

static void _cinit_(void)
{
    CONSOLE_SCREEN_BUFFER_INFO bi;
    if (_cinit) return;
    _cinit = 1;
    _hout = GetStdHandle(STD_OUTPUT_HANDLE);
    _hin = GetStdHandle(STD_INPUT_HANDLE);
    fflush(stdout);
    if (GetConsoleScreenBufferInfo(_hout, &bi)) {
        _isconsole = 1;
        _cols = bi.dwSize.X;
        _rows = bi.srWindow.Bottom - bi.srWindow.Top + 1;
        if (_rows > 50 || _rows < 1) _rows = 25;
        _attr = _normattr = bi.wAttributes & 0xFF;
    }
    _winr = _cols - 1;
    _winb = _rows - 1;
}

static COORD _xy(int x, int y) { COORD c; c.X = (SHORT)x; c.Y = (SHORT)y; return c; }

static void _getcur(int *x, int *y)
{
    CONSOLE_SCREEN_BUFFER_INFO bi;
    if (GetConsoleScreenBufferInfo(_hout, &bi)) { *x = bi.dwCursorPosition.X; *y = bi.dwCursorPosition.Y; }
    else { *x = 0; *y = 0; }
}

static void _scrollup(int top, int bottom, int left, int right, int lines)
{
    SMALL_RECT r;
    CHAR_INFO fill;
    DWORD n;
    int y;
    if (!_isconsole) return;
    if (lines <= 0 || lines > bottom - top) {
        for (y = top; y <= bottom; y++) {
            FillConsoleOutputCharacterA(_hout, ' ', right - left + 1, _xy(left, y), &n);
            FillConsoleOutputAttribute(_hout, (WORD)_attr, right - left + 1, _xy(left, y), &n);
        }
        return;
    }
    r.Left = (SHORT)left; r.Right = (SHORT)right; r.Top = (SHORT)(top + lines); r.Bottom = (SHORT)bottom;
    fill.Char.AsciiChar = ' ';
    fill.Attributes = (WORD)_attr;
    {
        SMALL_RECT clip;
        clip.Left = (SHORT)left; clip.Right = (SHORT)right; clip.Top = (SHORT)top; clip.Bottom = (SHORT)bottom;
        ScrollConsoleScreenBufferA(_hout, &r, &clip, _xy(left, top), &fill);
    }
}

static void _scrolldown(int top, int bottom, int left, int right, int lines)
{
    SMALL_RECT r, clip;
    CHAR_INFO fill;
    if (!_isconsole) return;
    r.Left = (SHORT)left; r.Right = (SHORT)right; r.Top = (SHORT)top; r.Bottom = (SHORT)(bottom - lines);
    clip.Left = (SHORT)left; clip.Right = (SHORT)right; clip.Top = (SHORT)top; clip.Bottom = (SHORT)bottom;
    fill.Char.AsciiChar = ' ';
    fill.Attributes = (WORD)_attr;
    ScrollConsoleScreenBufferA(_hout, &r, &clip, _xy(left, top + lines), &fill);
}

int putch(int c)
{
    int x, y;
    DWORD n;
    char ch = (char)c;
    _cinit_();
    if (!_isconsole) { _write(1, &ch, 1); return c; }
    _getcur(&x, &y);
    switch (c) {
    case '\r': x = _winl; break;
    case '\n': y++; break;
    case '\b': if (x > _winl) x--; break;
    case 7: Beep(800, 100); return c;
    default:
        WriteConsoleOutputCharacterA(_hout, &ch, 1, _xy(x, y), &n);
        FillConsoleOutputAttribute(_hout, (WORD)_attr, 1, _xy(x, y), &n);
        x++;
        break;
    }
    if (x > _winr) { x = _winl; y++; }
    if (y > _winb) {
        if (_wscroll) _scrollup(_wint, _winb, _winl, _winr, 1);
        y = _winb;
    }
    SetConsoleCursorPosition(_hout, _xy(x, y));
    return c;
}

int cputs(const char *s) { int c = 0; while (*s) c = putch(*s++); return c; }

void gotoxy(int x, int y)
{
    _cinit_();
    x = _winl + x - 1; y = _wint + y - 1;
    if (x < _winl || x > _winr || y < _wint || y > _winb) return;
    SetConsoleCursorPosition(_hout, _xy(x, y));
}

int wherex(void) { int x, y; _cinit_(); _getcur(&x, &y); return x - _winl + 1; }
int wherey(void) { int x, y; _cinit_(); _getcur(&x, &y); return y - _wint + 1; }

void clrscr(void)
{
    _cinit_();
    fflush(stdout);
    _scrollup(_wint, _winb, _winl, _winr, 0);
    SetConsoleCursorPosition(_hout, _xy(_winl, _wint));
}

void clreol(void)
{
    int x, y;
    DWORD n;
    _cinit_();
    _getcur(&x, &y);
    FillConsoleOutputCharacterA(_hout, ' ', _winr - x + 1, _xy(x, y), &n);
    FillConsoleOutputAttribute(_hout, (WORD)_attr, _winr - x + 1, _xy(x, y), &n);
}

void delline(void) { int x, y; _cinit_(); _getcur(&x, &y); _scrollup(y, _winb, _winl, _winr, 1); }
void insline(void) { int x, y; _cinit_(); _getcur(&x, &y); _scrolldown(y, _winb, _winl, _winr, 1); }

void window(int left, int top, int right, int bottom)
{
    _cinit_();
    left--; top--; right--; bottom--;
    if (left < 0 || top < 0 || right >= _cols || bottom >= _rows || left > right || top > bottom) return;
    _winl = left; _wint = top; _winr = right; _winb = bottom;
    SetConsoleCursorPosition(_hout, _xy(_winl, _wint));
}

static void _setattr(int a) { _cinit_(); _attr = a & 0xFF; if (_isconsole) SetConsoleTextAttribute(_hout, (WORD)_attr); }
void textcolor(int c) { _cinit_(); _setattr((_attr & 0x70) | (c & 0x8F)); }
void textbackground(int c) { _cinit_(); _setattr((_attr & 0x8F) | ((c & 7) << 4)); }
void textattr(int a) { _setattr(a); }
void highvideo(void) { _cinit_(); _setattr(_attr | 8); }
void lowvideo(void) { _cinit_(); _setattr(_attr & ~8); }
void normvideo(void) { _setattr(_normattr); }
void textmode(int mode) { (void)mode; _cinit_(); _winl = _wint = 0; _winr = _cols - 1; _winb = _rows - 1; _setattr(_normattr); }

void _setcursortype(int t)
{
    CONSOLE_CURSOR_INFO ci;
    _cinit_();
    ci.bVisible = t != _NOCURSOR;
    ci.dwSize = t == _SOLIDCURSOR ? 100 : 15;
    SetConsoleCursorInfo(_hout, &ci);
}

void gettextinfo(struct text_info *r)
{
    int x, y;
    _cinit_();
    _getcur(&x, &y);
    r->winleft = (unsigned char)(_winl + 1); r->wintop = (unsigned char)(_wint + 1);
    r->winright = (unsigned char)(_winr + 1); r->winbottom = (unsigned char)(_winb + 1);
    r->attribute = (unsigned char)_attr; r->normattr = (unsigned char)_normattr; r->currmode = C80;
    r->screenheight = (unsigned char)_rows; r->screenwidth = (unsigned char)_cols;
    r->curx = (unsigned char)(x - _winl + 1); r->cury = (unsigned char)(y - _wint + 1);
}

int gettext(int left, int top, int right, int bottom, void *dest)
{
    int w = right - left + 1, h = bottom - top + 1, i;
    CHAR_INFO *buf;
    SMALL_RECT r;
    unsigned char *d = (unsigned char *)dest;
    _cinit_();
    buf = (CHAR_INFO *)malloc(w * h * sizeof(CHAR_INFO));
    if (!buf) return 0;
    r.Left = (SHORT)(left - 1); r.Top = (SHORT)(top - 1); r.Right = (SHORT)(right - 1); r.Bottom = (SHORT)(bottom - 1);
    ReadConsoleOutputA(_hout, buf, _xy(w, h), _xy(0, 0), &r);
    for (i = 0; i < w * h; i++) { d[2 * i] = (unsigned char)buf[i].Char.AsciiChar; d[2 * i + 1] = (unsigned char)buf[i].Attributes; }
    free(buf);
    return 1;
}

int puttext(int left, int top, int right, int bottom, void *src)
{
    int w = right - left + 1, h = bottom - top + 1, i;
    CHAR_INFO *buf;
    SMALL_RECT r;
    unsigned char *s = (unsigned char *)src;
    _cinit_();
    buf = (CHAR_INFO *)malloc(w * h * sizeof(CHAR_INFO));
    if (!buf) return 0;
    for (i = 0; i < w * h; i++) { buf[i].Char.UnicodeChar = 0; buf[i].Char.AsciiChar = (char)s[2 * i]; buf[i].Attributes = s[2 * i + 1]; }
    r.Left = (SHORT)(left - 1); r.Top = (SHORT)(top - 1); r.Right = (SHORT)(right - 1); r.Bottom = (SHORT)(bottom - 1);
    WriteConsoleOutputA(_hout, buf, _xy(w, h), _xy(0, 0), &r);
    free(buf);
    return 1;
}

int movetext(int left, int top, int right, int bottom, int dl, int dt)
{
    int w = right - left + 1, h = bottom - top + 1;
    char *buf = (char *)malloc(w * h * 2);
    if (!buf) return 0;
    gettext(left, top, right, bottom, buf);
    puttext(dl, dt, dl + w - 1, dt + h - 1, buf);
    free(buf);
    return 1;
}

/* BIOS scan code for a key that has no ASCII code (with the Shift/Ctrl/Alt variants), or 0 */
int __pckey(int vk, int scan, int sh, int ct, int alt)
{
    if (vk >= 0x70 && vk <= 0x79) {            /* F1-F10 */
        int f = vk - 0x70;
        if (alt) return 0x68 + f;
        if (ct) return 0x5E + f;
        if (sh) return 0x54 + f;
        return 0x3B + f;
    }
    if (vk == 0x7A) return alt ? 0x8B : ct ? 0x89 : sh ? 0x87 : 0x85;    /* F11 */
    if (vk == 0x7B) return alt ? 0x8C : ct ? 0x8A : sh ? 0x88 : 0x86;    /* F12 */
    switch (vk) {
    case 0x25: return ct ? 0x73 : alt ? 0x9B : 0x4B;        /* left */
    case 0x27: return ct ? 0x74 : alt ? 0x9D : 0x4D;        /* right */
    case 0x26: return ct ? 0x8D : alt ? 0x98 : 0x48;        /* up */
    case 0x28: return ct ? 0x91 : alt ? 0xA0 : 0x50;        /* down */
    case 0x24: return ct ? 0x77 : alt ? 0x97 : 0x47;        /* home */
    case 0x23: return ct ? 0x75 : alt ? 0x9F : 0x4F;        /* end */
    case 0x21: return ct ? 0x84 : alt ? 0x99 : 0x49;        /* page up */
    case 0x22: return ct ? 0x76 : alt ? 0xA1 : 0x51;        /* page down */
    case 0x2D: return ct ? 0x92 : alt ? 0xA2 : 0x52;        /* insert */
    case 0x2E: return ct ? 0x93 : alt ? 0xA3 : 0x53;        /* delete */
    case 0x0C: return 0x4C;                                  /* keypad 5 */
    }
    if (alt) {
        if (vk >= '1' && vk <= '9') return 0x78 + vk - '1';
        if (vk == '0') return 0x81;
        if (vk >= 'A' && vk <= 'Z') return scan;
        if (vk == 0xBD) return 0x82;            /* - */
        if (vk == 0xBB) return 0x83;            /* = */
    }
    if (sh && vk == 0x09) return 0x0F;          /* shift-tab */
    return 0;
}

/* map a console key event to Turbo C getch() codes (0 followed by the scan code for extended keys) */
static int _keycode(KEY_EVENT_RECORD *k)
{
    int c = (unsigned char)k->uChar.AsciiChar;
    DWORD st = k->dwControlKeyState;
    int alt = (st & 3) != 0 && !(st & 0x0C), ext;
    switch (k->wVirtualKeyCode) {
    case 0x10: case 0x11: case 0x12: case 0x14: case 0x90: case 0x91: return -1;   /* shift/ctrl/alt/locks */
    }
    ext = __pckey(k->wVirtualKeyCode, k->wVirtualScanCode & 0xFF, (st & 0x10) != 0, (st & 0x0C) != 0, alt);
    if (ext && (!c || alt || k->wVirtualKeyCode == 0x09)) return 0x100 | ext;
    if (c) return c;
    return -1;
}

static int _readkey(int wait)
{
    INPUT_RECORD ir;
    DWORD n;
    int k;
    for (;;) {
        if (!wait) {
            if (!GetNumberOfConsoleInputEvents(_hin, &n) || n == 0) return -1;
            PeekConsoleInputA(_hin, &ir, 1, &n);
            if (n == 0) return -1;
            if (ir.EventType != KEY_EVENT || !ir.Event.KeyEvent.bKeyDown || _keycode(&ir.Event.KeyEvent) < 0) {
                ReadConsoleInputA(_hin, &ir, 1, &n);
                continue;
            }
            return _keycode(&ir.Event.KeyEvent);
        }
        if (!ReadConsoleInputA(_hin, &ir, 1, &n) || n == 0) return -1;
        if (ir.EventType != KEY_EVENT || !ir.Event.KeyEvent.bKeyDown) continue;
        k = _keycode(&ir.Event.KeyEvent);
        if (k >= 0) return k;
    }
}

int getch(void)
{
    int k;
    DWORD mode;
    unsigned char c;
    _cinit_();
    if (_ungotch >= 0) { k = _ungotch; _ungotch = -1; return k; }
    if (_pendscan >= 0) { k = _pendscan; _pendscan = -1; return k; }
    fflush(stdout);
    k = __bgi_getkey(1);
    if (k == -1) {
        if (GetConsoleMode(_hin, &mode)) {
            SetConsoleMode(_hin, 0);
            k = _readkey(1);
            SetConsoleMode(_hin, mode);
        } else {
            /* input redirected from a file */
            if (_read(0, &c, 1) != 1) return -1;
            if (c == '\n') c = '\r';
            return c;
        }
    }
    if (k > 0xFF) { _pendscan = k & 0xFF; return 0; }
    return k;
}

int getche(void) { int c = getch(); if (c > 0) putch(c); return c; }
int ungetch(int c) { if (_ungotch >= 0) return -1; _ungotch = c & 0xFF; return c; }

int kbhit(void)
{
    DWORD mode;
    int k;
    _cinit_();
    if (_ungotch >= 0 || _pendscan >= 0) return 1;
    k = __bgi_getkey(0);
    if (k >= 0) return 1;
    if (k == -2) return 0;      /* graphics window open, no key */
    if (!GetConsoleMode(_hin, &mode)) return 1;      /* redirected input: data is available */
    return _readkey(0) >= 0;
}

char *cgets(char *str)
{
    int max = (unsigned char)str[0], n = 0, c;
    char *p = str + 2;
    for (;;) {
        c = getch();
        if (c == '\r' || c == -1) break;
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
        if (c == '\r' || c == '\n' || c == -1) break;
        if (c == '\b') { if (n) n--; continue; }
        if (n < 8) buf[n++] = (char)c;
    }
    buf[n] = 0;
    putch('\r'); putch('\n');
    return buf;
}
#endif
