/* graphics.c - Borland Graphics Interface (BGI) compatible graphics library for RetroC
   Drivers are built in (no .BGI files needed): CGA, MCGA, EGA, EGA64, EGAMONO, VGA and a
   320x200x256 "SVGA256" user driver.  Stroked fonts are read from Borland .CHR files found
   in the initgraph() path or the current directory. */
#include <graphics.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <alloc.h>
#include <math.h>
#if defined(__WIN64__)
#include <_win64.h>
#include <_bgifont.h>
#endif

#define K_PLANAR 0      /* EGA/VGA 16 colour */
#define K_CGA4   1      /* 320x200x4 interleaved */
#define K_CGA2   2      /* 640x200x2 interleaved */
#define K_MONO   3      /* 640x480x2 linear (MCGA/VGA mode 11h) */
#define K_LINEAR 4      /* 320x200x256 */

#define USER256 20      /* driver number given to installuserdriver("SVGA256") */

struct _grmode {
    int driver, mode;
    int biosmode, kind, maxx, maxy, maxcolor, pages;
    unsigned pagesize, bpl, vseg;
    int xasp, yasp;
    char *name;
};

static struct _grmode _grmodes[] = {
    { CGA, CGAC0, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 CGA C0" },
    { CGA, CGAC1, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 CGA C1" },
    { CGA, CGAC2, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 CGA C2" },
    { CGA, CGAC3, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 CGA C3" },
    { CGA, CGAHI, 6, K_CGA2, 639, 199, 1, 1, 0, 80, 0xB800, 4167, 10000, "640 x 200 CGA" },
    { MCGA, MCGAC0, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 MCGA C0" },
    { MCGA, MCGAC1, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 MCGA C1" },
    { MCGA, MCGAC2, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 MCGA C2" },
    { MCGA, MCGAC3, 4, K_CGA4, 319, 199, 3, 1, 0, 80, 0xB800, 8333, 10000, "320 x 200 MCGA C3" },
    { MCGA, MCGAMED, 6, K_CGA2, 639, 199, 1, 1, 0, 80, 0xB800, 4167, 10000, "640 x 200 MCGA" },
    { MCGA, MCGAHI, 0x11, K_MONO, 639, 479, 1, 1, 0, 80, 0xA000, 10000, 10000, "640 x 480 MCGA" },
    { EGA, EGALO, 0x0E, K_PLANAR, 639, 199, 15, 4, 0x4000, 80, 0xA000, 4500, 10000, "640 x 200 EGA" },
    { EGA, EGAHI, 0x10, K_PLANAR, 639, 349, 15, 2, 0x8000, 80, 0xA000, 7750, 10000, "640 x 350 EGA" },
    { EGA64, EGA64LO, 0x0E, K_PLANAR, 639, 199, 15, 1, 0x4000, 80, 0xA000, 4500, 10000, "640 x 200 EGA" },
    { EGA64, EGA64HI, 0x10, K_PLANAR, 639, 349, 3, 1, 0x8000, 80, 0xA000, 7750, 10000, "640 x 350 EGA" },
    { EGAMONO, EGAMONOHI, 0x0F, K_PLANAR, 639, 349, 1, 1, 0x8000, 80, 0xA000, 7750, 10000, "640 x 350 EGA B&W" },
    { VGA, VGALO, 0x0E, K_PLANAR, 639, 199, 15, 4, 0x4000, 80, 0xA000, 4500, 10000, "640 x 200 VGA" },
    { VGA, VGAMED, 0x10, K_PLANAR, 639, 349, 15, 2, 0x8000, 80, 0xA000, 7750, 10000, "640 x 350 VGA" },
    { VGA, VGAHI, 0x12, K_PLANAR, 639, 479, 15, 1, 0, 80, 0xA000, 10000, 10000, "640 x 480 VGA" },
    { USER256, 0, 0x13, K_LINEAR, 319, 199, 255, 1, 0, 320, 0xA000, 8333, 10000, "320 x 200 256 Color VGA" },
    { -99, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
};

static struct _grmode *_gm;            /* current mode */
static int _grresult = grOk;
static int _grinit;
static int _groldmode = -1;
static int _grdriver, _grmodeno;
static char _grpath[80];
static int _gruserdrv;                /* installuserdriver registered SVGA256 */

static int _color, _bkcolor, _wmode;
static int _cpx, _cpy;
static struct viewporttype _vp;
static struct linesettingstype _ls;
static struct fillsettingstype _fs;
static unsigned char _userpat[8];
static struct textsettingstype _ts;
static struct palettetype _pal;
static struct arccoordstype _arc;
static int _xasp, _yasp;
static unsigned _pageofs;
static int _umx = 1, _udx = 1, _umy = 1, _udy = 1;     /* setusercharsize */

static unsigned char _fillpats[12][8] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF },
    { 0xFF, 0xFF, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00 },
    { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 },
    { 0xE0, 0xC1, 0x83, 0x07, 0x0E, 0x1C, 0x38, 0x70 },
    { 0xF0, 0x78, 0x3C, 0x1E, 0x0F, 0x87, 0xC3, 0xE1 },
    { 0xA5, 0xD2, 0x69, 0xB4, 0x5A, 0x2D, 0x96, 0x4B },
    { 0xFF, 0x88, 0x88, 0x88, 0xFF, 0x88, 0x88, 0x88 },
    { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 },
    { 0xCC, 0x33, 0xCC, 0x33, 0xCC, 0x33, 0xCC, 0x33 },
    { 0x80, 0x00, 0x08, 0x00, 0x80, 0x00, 0x08, 0x00 },
    { 0x88, 0x00, 0x22, 0x00, 0x88, 0x00, 0x22, 0x00 }
};
static unsigned _linepats[4] = { 0xFFFF, 0xCCCC, 0xF1F8, 0xF8F8 };

static struct palettetype _egadefault = { 16, { 0, 1, 2, 3, 4, 5, 20, 7, 56, 57, 58, 59, 60, 61, 62, 63 } };

/* ===================================================================== low level */

#if defined(__WIN64__)
/* ---- Windows: the screen is an in-memory framebuffer of colour indices shown in a window */
static unsigned char *_fb;              /* pages * (maxx+1)*(maxy+1) bytes */
static long _fbofs, _fbpage;            /* active page offset, bytes per page */
static int _visual;                     /* visible page */
static unsigned char _palreg[16];       /* attribute palette registers (EGA 6-bit colour numbers) */
static unsigned char _dac[256][3];      /* VGA DAC, 8-bit RGB */
static int _cgabg = -1;                 /* CGA background (modes 4/5) or foreground (mode 6) colour */
static int _cgapal, _cgaint;
static HWND _hwnd;
static HANDLE _wready, _keyev, _wthread;
static volatile int _kq[64];
static volatile int _kqh, _kqt;
static int _wfail;

#define FBP(x, y) (_fb + _fbofs + (long)(y) * (_gm->maxx + 1) + (x))

static void _rawplot(int x, int y, int c, int op)
{
    unsigned char *p = FBP(x, y);
    int m = _gm->maxcolor;
    switch (op) {
    case 0: *p = (unsigned char)(c & m); break;
    case 1: *p ^= (unsigned char)(c & m); break;
    case 2: *p |= (unsigned char)(c & m); break;
    case 3: *p &= (unsigned char)(c & m); break;
    default: *p = (unsigned char)(~c & m); break;
    }
}

static unsigned _rawget(int x, int y) { return *FBP(x, y); }

static void _egargb(int c, unsigned char *rgb)
{
    rgb[0] = (unsigned char)(((c >> 2) & 1) * 0xAA + ((c >> 5) & 1) * 0x55);
    rgb[1] = (unsigned char)(((c >> 1) & 1) * 0xAA + ((c >> 4) & 1) * 0x55);
    rgb[2] = (unsigned char)((c & 1) * 0xAA + ((c >> 3) & 1) * 0x55);
}

/* the standard VGA BIOS palette for mode 13h */
static void _dac256(void)
{
    static unsigned char grey[16] = { 0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63 };
    static unsigned char lv[9][5] = {
        { 0, 16, 31, 47, 63 }, { 31, 39, 47, 55, 63 }, { 45, 49, 54, 58, 63 },
        { 0, 7, 14, 21, 28 }, { 14, 17, 21, 24, 28 }, { 20, 22, 24, 26, 28 },
        { 0, 4, 8, 12, 16 }, { 8, 10, 12, 14, 16 }, { 11, 12, 13, 15, 16 } };
    static unsigned char ega16[16] = { 0, 1, 2, 3, 4, 5, 20, 7, 56, 57, 58, 59, 60, 61, 62, 63 };
    int i, g, h, r, gg, b, n = 32;
    for (i = 0; i < 16; i++) _egargb(ega16[i], _dac[i]);
    for (i = 0; i < 16; i++) _dac[16 + i][0] = _dac[16 + i][1] = _dac[16 + i][2] = (unsigned char)(grey[i] * 255 / 63);
    for (g = 0; g < 9; g++) {
        unsigned char *L = lv[g];
        for (h = 0; h < 24; h++, n++) {
            if (h <= 4) { r = L[h]; gg = L[0]; b = L[4]; }
            else if (h <= 8) { r = L[4]; gg = L[0]; b = L[8 - h]; }
            else if (h <= 12) { r = L[4]; gg = L[h - 8]; b = L[0]; }
            else if (h <= 16) { r = L[16 - h]; gg = L[4]; b = L[0]; }
            else if (h <= 20) { r = L[0]; gg = L[4]; b = L[h - 16]; }
            else { r = L[0]; gg = L[24 - h]; b = L[4]; }
            _dac[n][0] = (unsigned char)(r * 255 / 63);
            _dac[n][1] = (unsigned char)(gg * 255 / 63);
            _dac[n][2] = (unsigned char)(b * 255 / 63);
        }
    }
    for (; n < 256; n++) _dac[n][0] = _dac[n][1] = _dac[n][2] = 0;
}

/* what a BIOS mode set does to the colour hardware */
static void _resetdac(void)
{
    int i;
    for (i = 0; i < 256; i++) _dac[i][0] = _dac[i][1] = _dac[i][2] = 0;
    if (_gm->kind == K_LINEAR) _dac256();
    else for (i = 0; i < 64; i++) _egargb(i, _dac[i]);
    for (i = 0; i < 16; i++) _palreg[i] = (unsigned char)(i < 8 && i != 6 ? i : i == 6 ? 20 : i + 48);
    _cgabg = -1;
}

static void _cgacolor(int c, RGBQUAD *q)
{
    static unsigned char ega16[16] = { 0, 1, 2, 3, 4, 5, 20, 7, 56, 57, 58, 59, 60, 61, 62, 63 };
    unsigned char rgb[3];
    _egargb(ega16[c & 15], rgb);
    q->rgbRed = rgb[0]; q->rgbGreen = rgb[1]; q->rgbBlue = rgb[2]; q->rgbReserved = 0;
}

/* palette as the monitor would show it */
static void _screenpal(RGBQUAD *q)
{
    int i;
    memset(q, 0, 256 * sizeof(RGBQUAD));
    switch (_gm->kind) {
    case K_PLANAR:
        for (i = 0; i < 16; i++) {
            unsigned char *c = _dac[_palreg[i] & 63];
            q[i].rgbRed = c[0]; q[i].rgbGreen = c[1]; q[i].rgbBlue = c[2];
        }
        break;
    case K_LINEAR:
        for (i = 0; i < 256; i++) { q[i].rgbRed = _dac[i][0]; q[i].rgbGreen = _dac[i][1]; q[i].rgbBlue = _dac[i][2]; }
        break;
    case K_CGA4: {
        static unsigned char cp[4][3] = { { 2, 4, 6 }, { 10, 12, 14 }, { 3, 5, 7 }, { 11, 13, 15 } };
        _cgacolor(_cgabg < 0 ? 0 : _cgabg, &q[0]);
        for (i = 0; i < 3; i++) _cgacolor(cp[_cgapal * 2 + _cgaint][i], &q[i + 1]);
        break;
    }
    case K_CGA2:
        _cgacolor(0, &q[0]);
        _cgacolor(_cgabg < 0 ? 15 : _cgabg, &q[1]);
        break;
    default:
        _cgacolor(0, &q[0]);
        _cgacolor(15, &q[1]);
        break;
    }
}

static void _keypush(int k)
{
    int n = (_kqt + 1) & 63;
    if (n == _kqh) return;
    _kq[_kqt] = k;
    _kqt = n;
    SetEvent(_keyev);
}

int __pckey(int vk, int scan, int shift, int ctrl, int alt);   /* w64_conio.c */

static LRESULT _wndproc(HWND h, UINT32 msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        RECT rc;
        struct { BITMAPINFOHEADER h; RGBQUAD pal[256]; } bi;
        HDC dc = BeginPaint(h, &ps);
        if (_gm && _fb) {
            int w = _gm->maxx + 1, ht = _gm->maxy + 1;
            GetClientRect(h, &rc);
            memset(&bi.h, 0, sizeof bi.h);
            bi.h.biSize = sizeof bi.h;
            bi.h.biWidth = w;
            bi.h.biHeight = -ht;
            bi.h.biPlanes = 1;
            bi.h.biBitCount = 8;
            bi.h.biClrUsed = 256;
            _screenpal(bi.pal);
            SetStretchBltMode(dc, COLORONCOLOR);
            StretchDIBits(dc, 0, 0, rc.right, rc.bottom, 0, 0, w, ht, _fb + (long)_visual * _fbpage, &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_TIMER: InvalidateRect(h, 0, 0); return 0;
    case WM_CHAR: _keypush((int)(wp & 0xFF)); return 0;
    case WM_SYSCHAR: return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        int k = __pckey((int)wp, (int)((lp >> 16) & 0xFF), GetKeyState(0x10) < 0, GetKeyState(0x11) < 0, msg == WM_SYSKEYDOWN);
        if (k) { _keypush(0x100 | k); return 0; }
        if (msg == WM_SYSKEYDOWN && wp == 0x73) break;      /* Alt+F4 closes */
        if (msg == WM_SYSKEYDOWN) return 0;
        break;
    }
    case WM_CLOSE: ExitProcess(0); return 0;
    case WM_USER: DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

static DWORD _bgithread(void *arg)
{
    WNDCLASSEXA wc;
    MSG m;
    RECT r;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    static int registered;
    (void)arg;
    if (!registered) {
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = _wndproc;
        wc.hInstance = GetModuleHandleA(0);
        wc.hCursor = LoadCursorA(0, (const char *)32512);
        wc.lpszClassName = "RetroCBGI";
        RegisterClassExA(&wc);
        registered = 1;
    }
    r.left = 0; r.top = 0; r.right = 640; r.bottom = 480;
    AdjustWindowRect(&r, style, 0);
    _hwnd = CreateWindowExA(0, "RetroCBGI", "BGI", style, CW_USEDEFAULT, CW_USEDEFAULT,
                            r.right - r.left, r.bottom - r.top, 0, 0, wc.hInstance, 0);
    if (!_hwnd) { _wfail = 1; SetEvent(_wready); return 0; }
    SetWindowTextA(_hwnd, _gm->name);
    ShowWindow(_hwnd, SW_SHOW);
    UpdateWindow(_hwnd);
    SetForegroundWindow(_hwnd);
    SetTimer(_hwnd, 1, 15, 0);
    SetEvent(_wready);
    while (GetMessageA(&m, 0, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    _hwnd = 0;
    return 0;
}

static void _winopen(void)
{
    char *e;
    if (_hwnd || _wfail) { if (_hwnd) SetWindowTextA(_hwnd, _gm->name); return; }
    e = getenv("RETROC_BGI_NOWINDOW");
    if (e && *e) { _wfail = 1; return; }
    if (!_wready) { _wready = CreateEventA(0, 0, 0, 0); _keyev = CreateEventA(0, 0, 0, 0); }
    _wthread = CreateThread(0, 0, _bgithread, 0, 0, 0);
    if (!_wthread) { _wfail = 1; return; }
    WaitForSingleObject(_wready, 5000);
}

static void _winclose(void)
{
    if (_hwnd) {
        PostMessageA(_hwnd, WM_USER, 0, 0);
        WaitForSingleObject(_wthread, 2000);
        CloseHandle(_wthread);
        _hwnd = 0;
    }
    _wfail = 0;
    _kqh = _kqt = 0;
}

/* keyboard for conio while the graphics window is open: -1 no window, -2 no key (wait=0) */
int __bgi_getkey(int wait)
{
    int k;
    if (!_hwnd) return -1;
    for (;;) {
        if (_kqh != _kqt) {
            k = _kq[_kqh];
            if (wait) _kqh = (_kqh + 1) & 63;
            return k;
        }
        if (!wait) return -2;
        WaitForSingleObject(_keyev, 50);
        if (!_hwnd) return -1;
    }
}

/* allocate the framebuffer for a mode (what the BIOS mode set does) */
static int _setmodefb(struct _grmode *m)
{
    long sz = (long)(m->maxx + 1) * (m->maxy + 1);
    unsigned char *nb = (unsigned char *)realloc(_fb, (size_t)(sz * m->pages));
    if (!nb) return 0;
    _fb = nb;
    memset(_fb, 0, (size_t)(sz * m->pages));
    _fbpage = sz;
    _fbofs = 0;
    _visual = 0;
    _gm = m;
    _resetdac();
    return 1;
}

static void _savebmp(const char *path)
{
    FILE *f;
    RGBQUAD pal[256];
    int w, h, y;
    long rowsz;
    unsigned char hdr[54];
    if (!_gm || !_fb || !(f = fopen(path, "wb"))) return;
    w = _gm->maxx + 1; h = _gm->maxy + 1;
    rowsz = w;
    _screenpal(pal);
    memset(hdr, 0, sizeof hdr);
    {
        long off = 54 + 1024, total = off + rowsz * h;
        hdr[0] = 'B'; hdr[1] = 'M';
        hdr[2] = (unsigned char)total; hdr[3] = (unsigned char)(total >> 8); hdr[4] = (unsigned char)(total >> 16); hdr[5] = (unsigned char)(total >> 24);
        hdr[10] = (unsigned char)off; hdr[11] = (unsigned char)(off >> 8);
        hdr[14] = 40;
        hdr[18] = (unsigned char)w; hdr[19] = (unsigned char)(w >> 8);
        hdr[22] = (unsigned char)h; hdr[23] = (unsigned char)(h >> 8);
        hdr[26] = 1; hdr[28] = 8;
        hdr[46] = 0; hdr[47] = 1;     /* 256 colours used */
    }
    fwrite(hdr, 1, 54, f);
    fwrite(pal, 4, 256, f);
    for (y = h - 1; y >= 0; y--) fwrite(_fb + (long)_visual * _fbpage + (long)y * w, 1, (size_t)rowsz, f);
    fclose(f);
}

#else /* DOS */

#define GC(i, v) outport(0x3CE, ((unsigned)(v) << 8) | (i))

static void _gc_begin(int xorop)
{
    GC(5, 2);                         /* write mode 2 */
    GC(3, xorop ? 0x18 : 0);          /* function: replace or XOR */
}

static void _gc_end(void)
{
    GC(8, 0xFF);
    GC(5, 0);
    GC(3, 0);
}

static unsigned _rawget(int x, int y);

/* plot in absolute coordinates, no clipping.  op: 0 copy, 1 xor, 2 or, 3 and, 4 not */
static void _rawplot(int x, int y, int c, int op)
{
    unsigned char far *p;
    unsigned char m, v;
    unsigned off;
    switch (_gm->kind) {
    case K_PLANAR:
        if (op >= 2) {
            /* OR/AND through read-modify-write of the pixel value */
            unsigned cur = _rawget(x, y);
            if (op == 2) c |= cur; else if (op == 3) c &= cur; else c = ~c;
            op = 0;
        }
        p = (unsigned char far *)MK_FP(0xA000, _pageofs + y * 80 + (x >> 3));
        GC(8, 0x80 >> (x & 7));
        GC(5, 2);
        GC(3, op == 1 ? 0x18 : 0);
        v = *p;
        *p = (unsigned char)c;
        GC(8, 0xFF); GC(5, 0); GC(3, 0);
        (void)v;
        return;
    case K_LINEAR:
        p = (unsigned char far *)MK_FP(0xA000, y * 320 + x);
        switch (op) {
        case 0: *p = (unsigned char)c; break;
        case 1: *p ^= (unsigned char)c; break;
        case 2: *p |= (unsigned char)c; break;
        case 3: *p &= (unsigned char)c; break;
        default: *p = (unsigned char)~c; break;
        }
        return;
    case K_CGA4: {
        int sh = 6 - 2 * (x & 3);
        off = (y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 2);
        p = (unsigned char far *)MK_FP(0xB800, off);
        c &= 3;
        m = (unsigned char)(3 << sh);
        switch (op) {
        case 0: *p = (*p & ~m) | (c << sh); break;
        case 1: *p ^= (unsigned char)(c << sh); break;
        case 2: *p |= (unsigned char)(c << sh); break;
        case 3: *p &= (unsigned char)((c << sh) | ~m); break;
        default: *p = (*p & ~m) | ((~c & 3) << sh); break;
        }
        return;
    }
    case K_CGA2: case K_MONO:
        if (_gm->kind == K_CGA2) off = (y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 3);
        else off = y * 80 + (x >> 3);
        p = (unsigned char far *)MK_FP(_gm->vseg, off);
        m = (unsigned char)(0x80 >> (x & 7));
        c &= 1;
        switch (op) {
        case 0: if (c) *p |= m; else *p &= ~m; break;
        case 1: if (c) *p ^= m; break;
        case 2: if (c) *p |= m; break;
        case 3: if (!c) *p &= ~m; break;
        default: if (c) *p &= ~m; else *p |= m; break;
        }
        return;
    }
}

static unsigned _rawget(int x, int y)
{
    unsigned char far *p;
    unsigned c = 0;
    int pl;
    switch (_gm->kind) {
    case K_PLANAR:
        p = (unsigned char far *)MK_FP(0xA000, _pageofs + y * 80 + (x >> 3));
        for (pl = 0; pl < 4; pl++) {
            GC(4, pl);
            if (*p & (0x80 >> (x & 7))) c |= 1 << pl;
        }
        GC(4, 0);
        return c;
    case K_LINEAR:
        return *(unsigned char far *)MK_FP(0xA000, y * 320 + x);
    case K_CGA4:
        p = (unsigned char far *)MK_FP(0xB800, (y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 2));
        return (*p >> (6 - 2 * (x & 3))) & 3;
    case K_CGA2:
        p = (unsigned char far *)MK_FP(0xB800, (y & 1) * 0x2000 + (y >> 1) * 80 + (x >> 3));
        return (*p >> (7 - (x & 7))) & 1;
    case K_MONO:
        p = (unsigned char far *)MK_FP(0xA000, y * 80 + (x >> 3));
        return (*p >> (7 - (x & 7))) & 1;
    }
    return 0;
}

#endif /* DOS low level */

/* clip rectangle in absolute coordinates */
static int _cl, _ct, _cr, _cb;

static void _setclip(void)
{
    if (_vp.clip) { _cl = _vp.left; _ct = _vp.top; _cr = _vp.right; _cb = _vp.bottom; }
    else { _cl = 0; _ct = 0; _cr = _gm->maxx; _cb = _gm->maxy; }
}

/* plot with clipping, absolute coordinates */
static void _plot(int x, int y, int c, int op)
{
    if (x < _cl || x > _cr || y < _ct || y > _cb) return;
    _rawplot(x, y, c, op);
}

/* horizontal span, absolute coordinates, solid colour or fill pattern */
static void _span(int x1, int x2, int y, int c, unsigned char far *pat, int bk)
{
    int t, x;
    unsigned char pb;
    if (x1 > x2) { t = x1; x1 = x2; x2 = t; }
    if (y < _ct || y > _cb) return;
    if (x1 < _cl) x1 = _cl;
    if (x2 > _cr) x2 = _cr;
    if (x1 > x2) return;
    pb = pat ? pat[y & 7] : 0xFF;
#if defined(__WIN64__)
    if (pb == 0xFF) { memset(FBP(x1, y), c & _gm->maxcolor, x2 - x1 + 1); return; }
    if (pb == 0x00) { memset(FBP(x1, y), bk & _gm->maxcolor, x2 - x1 + 1); return; }
#else
    if (_gm->kind == K_PLANAR) {
        unsigned char far *p = (unsigned char far *)MK_FP(0xA000, _pageofs + y * 80 + (x1 >> 3));
        int b1 = x1 >> 3, b2 = x2 >> 3, b;
        unsigned char lm = (unsigned char)(0xFF >> (x1 & 7)), rm = (unsigned char)(0xFF << (7 - (x2 & 7)));
        unsigned char v;
        _gc_begin(0);
        for (b = b1; b <= b2; b++, p++) {
            unsigned char m = 0xFF;
            if (b == b1) m &= lm;
            if (b == b2) m &= rm;
            if (m & pb) { GC(8, m & pb); v = *p; *p = (unsigned char)c; }
            if (m & ~pb) { GC(8, m & ~pb); v = *p; *p = (unsigned char)bk; }
        }
        (void)v;
        _gc_end();
        return;
    }
    if (_gm->kind == K_LINEAR && pb == 0xFF) {
        _fmemset(MK_FP(0xA000, y * 320 + x1), c, x2 - x1 + 1);
        return;
    }
#endif
    for (x = x1; x <= x2; x++) _rawplot(x, y, (pb & (0x80 >> (x & 7))) ? c : bk, 0);
}

static unsigned char far *_curpat(void)
{
    if (_fs.pattern == USER_FILL) return (unsigned char far *)_userpat;
    if (_fs.pattern >= 0 && _fs.pattern < USER_FILL) return (unsigned char far *)_fillpats[_fs.pattern];
    return (unsigned char far *)_fillpats[SOLID_FILL];
}

/* colour index used for "background" pixels in fills: palette entry 0 in 16-colour modes */
static int _bkcolor_index(void)
{
    if (_gm->kind == K_LINEAR) return _bkcolor;
    return 0;
}

static void _fillspan(int x1, int x2, int y)
{
    if (_fs.pattern == EMPTY_FILL) _span(x1, x2, y, _bkcolor_index(), 0, 0);
    else _span(x1, x2, y, _fs.color, _curpat(), _bkcolor_index());
}


/* ===================================================================== lines */

static unsigned _lpat;
static int _lpbit;

static void _lplot(int x, int y)
{
    if (_lpat & (0x8000u >> (_lpbit & 15))) _plot(x, y, _color, _wmode == XOR_PUT ? 1 : 0);
    _lpbit++;
}

static void _bline(int x1, int y1, int x2, int y2)
{
    int dx = abs(x2 - x1), dy = abs(y2 - y1);
    int sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1;
    int err = dx - dy, e2;
    for (;;) {
        _lplot(x1, y1);
        if (x1 == x2 && y1 == y2) break;
        e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x1 += sx; }
        if (e2 < dx) { err += dx; y1 += sy; }
    }
}

/* line in absolute coordinates with current style and thickness */
static void _aline(int x1, int y1, int x2, int y2)
{
    _lpat = _ls.linestyle == USERBIT_LINE ? _ls.upattern : _linepats[_ls.linestyle & 3];
    _setclip();
    if (_ls.thickness == THICK_WIDTH) {
        if (abs(x2 - x1) >= abs(y2 - y1)) {
            _lpbit = 0; _bline(x1, y1 - 1, x2, y2 - 1);
            _lpbit = 0; _bline(x1, y1, x2, y2);
            _lpbit = 0; _bline(x1, y1 + 1, x2, y2 + 1);
        } else {
            _lpbit = 0; _bline(x1 - 1, y1, x2 - 1, y2);
            _lpbit = 0; _bline(x1, y1, x2, y2);
            _lpbit = 0; _bline(x1 + 1, y1, x2 + 1, y2);
        }
    } else {
        _lpbit = 0;
        _bline(x1, y1, x2, y2);
    }
}

#define CHECKINIT if (!_grinit) { _grresult = grNoInitGraph; return; }

void line(int x1, int y1, int x2, int y2)
{
    CHECKINIT
    _aline(x1 + _vp.left, y1 + _vp.top, x2 + _vp.left, y2 + _vp.top);
}

void lineto(int x, int y) { line(_cpx, _cpy, x, y); _cpx = x; _cpy = y; }
void linerel(int dx, int dy) { lineto(_cpx + dx, _cpy + dy); }
void moveto(int x, int y) { _cpx = x; _cpy = y; }
void moverel(int dx, int dy) { _cpx += dx; _cpy += dy; }
int getx(void) { return _cpx; }
int gety(void) { return _cpy; }

void rectangle(int left, int top, int right, int bottom)
{
    CHECKINIT
    line(left, top, right, top);
    line(right, top, right, bottom);
    line(right, bottom, left, bottom);
    line(left, bottom, left, top);
}

void drawpoly(int n, int far *pts)
{
    int i;
    CHECKINIT
    for (i = 0; i < n - 1; i++) line(pts[2 * i], pts[2 * i + 1], pts[2 * i + 2], pts[2 * i + 3]);
}

void putpixel(int x, int y, int color)
{
    CHECKINIT
    _setclip();
    _plot(x + _vp.left, y + _vp.top, color, 0);
}

unsigned getpixel(int x, int y)
{
    x += _vp.left;
    y += _vp.top;
    if (!_grinit || x < 0 || y < 0 || x > _gm->maxx || y > _gm->maxy) return 0;
    return _rawget(x, y);
}

/* ===================================================================== fills */

void bar(int left, int top, int right, int bottom)
{
    int y, t;
    CHECKINIT
    if (left > right) { t = left; left = right; right = t; }
    if (top > bottom) { t = top; top = bottom; bottom = t; }
    _setclip();
    for (y = top; y <= bottom; y++) _fillspan(left + _vp.left, right + _vp.left, y + _vp.top);
}

void bar3d(int left, int top, int right, int bottom, int depth, int topflag)
{
    CHECKINIT
    bar(left, top, right, bottom);
    rectangle(left, top, right, bottom);
    if (depth) {
        line(right, bottom, right + depth, bottom - depth);
        line(right + depth, bottom - depth, right + depth, top - depth);
        if (topflag) {
            line(left, top, left + depth, top - depth);
            line(left + depth, top - depth, right + depth, top - depth);
            line(right, top, right + depth, top - depth);
        }
    }
}

/* scanline polygon fill (even-odd), points in absolute coordinates */
static void _polyfill(int n, int far *pts)
{
    int ymin, ymax, y, i, j, k, nx;
    int xs[64];
    if (n < 3) return;
    ymin = ymax = pts[1];
    for (i = 1; i < n; i++) {
        if (pts[2 * i + 1] < ymin) ymin = pts[2 * i + 1];
        if (pts[2 * i + 1] > ymax) ymax = pts[2 * i + 1];
    }
    _setclip();
    if (ymin < _ct) ymin = _ct;
    if (ymax > _cb) ymax = _cb;
    for (y = ymin; y <= ymax; y++) {
        nx = 0;
        for (i = 0, j = n - 1; i < n; j = i++) {
            long x1 = pts[2 * j], y1 = pts[2 * j + 1], x2 = pts[2 * i], y2 = pts[2 * i + 1];
            if (y1 == y2) continue;
            if ((y >= y1 && y < y2) || (y >= y2 && y < y1)) {
                if (nx < 64) xs[nx++] = (int)(x1 + ((long)y - y1) * (x2 - x1) / (y2 - y1));
            }
        }
        /* sort intersections */
        for (i = 1; i < nx; i++) {
            k = xs[i];
            for (j = i - 1; j >= 0 && xs[j] > k; j--) xs[j + 1] = xs[j];
            xs[j + 1] = k;
        }
        for (i = 0; i + 1 < nx; i += 2) _fillspan(xs[i], xs[i + 1], y);
    }
}

void fillpoly(int n, int far *pts)
{
    int i;
    int far *abs_;
    CHECKINIT
    abs_ = (int far *)farmalloc(((unsigned long)n + 1) * 2 * sizeof(int));
    if (!abs_) { _grresult = grNoScanMem; return; }
    for (i = 0; i < n; i++) { abs_[2 * i] = pts[2 * i] + _vp.left; abs_[2 * i + 1] = pts[2 * i + 1] + _vp.top; }
    _polyfill(n, abs_);
    farfree(abs_);
    drawpoly(n, pts);
    if (n > 1 && (pts[0] != pts[2 * n - 2] || pts[1] != pts[2 * n - 1])) line(pts[2 * n - 2], pts[2 * n - 1], pts[0], pts[1]);
}

/* flood fill with the current pattern, bounded by 'border' */
void floodfill(int x, int y, int border)
{
    unsigned char far *seen;
    int far *stack;
    int sp = 0, w, h, xl, xr, yy, i, dy;
    unsigned long bytes;
    CHECKINIT
    x += _vp.left; y += _vp.top;
    _setclip();
    if (x < _cl || x > _cr || y < _ct || y > _cb) return;
    if ((int)_rawget(x, y) == border) return;
    w = _gm->maxx + 1; h = _gm->maxy + 1;
    bytes = ((unsigned long)w * h + 7) / 8;
    seen = (unsigned char far *)farcalloc(1, bytes);
    stack = (int far *)farmalloc(8192L * 2 * sizeof(int));
    if (!seen || !stack) { if (seen) farfree(seen); if (stack) farfree(stack); _grresult = grNoFloodMem; return; }
#define SEEN(px, py) (seen[((unsigned long)(py) * w + (px)) >> 3] & (0x80 >> (((unsigned long)(py) * w + (px)) & 7)))
#define MARK(px, py) (seen[((unsigned long)(py) * w + (px)) >> 3] |= (0x80 >> (((unsigned long)(py) * w + (px)) & 7)))
#define FILLABLE(px, py) ((px) >= _cl && (px) <= _cr && (py) >= _ct && (py) <= _cb && !SEEN(px, py) && (int)_rawget(px, py) != border)
    stack[sp++] = x; stack[sp++] = y;
    while (sp > 0) {
        y = stack[--sp]; x = stack[--sp];
        if (!FILLABLE(x, y)) continue;
        xl = xr = x;
        while (FILLABLE(xl - 1, y)) xl--;
        while (FILLABLE(xr + 1, y)) xr++;
        for (i = xl; i <= xr; i++) MARK(i, y);
        _fillspan(xl, xr, y);
        for (dy = -1; dy <= 1; dy += 2) {
            int inrun = 0;
            yy = y + dy;
            if (yy < _ct || yy > _cb) continue;
            for (i = xl; i <= xr; i++) {
                if (FILLABLE(i, yy)) {
                    if (!inrun && sp < 8192 * 2 - 2) { stack[sp++] = i; stack[sp++] = yy; inrun = 1; }
                } else inrun = 0;
            }
        }
    }
#undef SEEN
#undef MARK
#undef FILLABLE
    farfree(stack);
    farfree(seen);
}

/* ===================================================================== circles, arcs */

static int _yrad(int r) { return (int)((long)r * _xasp / _yasp); }

/* plot with line thickness (circles ignore the line style) */
static void _tplot(int x, int y)
{
    int op = _wmode == XOR_PUT ? 1 : 0;
    _plot(x, y, _color, op);
    if (_ls.thickness == THICK_WIDTH) {
        _plot(x + 1, y, _color, op); _plot(x - 1, y, _color, op);
        _plot(x, y + 1, _color, op); _plot(x, y - 1, _color, op);
    }
}

/* full ellipse outline, absolute centre (midpoint algorithm) */
static void _ellipse_full(int xc, int yc, int a, int b)
{
    long a2 = (long)a * a, b2 = (long)b * b, x = 0, y = b, d, dx, dy;
    if (a <= 0 || b <= 0) {
        if (a <= 0 && b <= 0) { _tplot(xc, yc); return; }
        _setclip();
        if (a <= 0) { for (y = -b; y <= b; y++) _tplot(xc, (int)(yc + y)); }
        else { for (x = -a; x <= a; x++) _tplot((int)(xc + x), yc); }
        return;
    }
    _setclip();
    d = b2 - a2 * b + a2 / 4;
    dx = 2 * b2 * x;
    dy = 2 * a2 * y;
    while (dx < dy) {
        _tplot((int)(xc + x), (int)(yc + y)); _tplot((int)(xc - x), (int)(yc + y));
        _tplot((int)(xc + x), (int)(yc - y)); _tplot((int)(xc - x), (int)(yc - y));
        if (d < 0) { x++; dx += 2 * b2; d += dx + b2; }
        else { x++; y--; dx += 2 * b2; dy -= 2 * a2; d += dx - dy + b2; }
    }
    d = (long)(b2 * (x * x + x) + a2 * (y - 1) * (y - 1) - a2 * b2);
    while (y >= 0) {
        _tplot((int)(xc + x), (int)(yc + y)); _tplot((int)(xc - x), (int)(yc + y));
        _tplot((int)(xc + x), (int)(yc - y)); _tplot((int)(xc - x), (int)(yc - y));
        if (d > 0) { y--; dy -= 2 * a2; d += a2 - dy; }
        else { y--; x++; dx += 2 * b2; dy -= 2 * a2; d += dx - dy + a2; }
    }
}

#define DEG2RAD 0.017453292519943295

/* elliptical arc, absolute centre, angles in degrees counter-clockwise from 3 o'clock */
static void _ellipse_arc(int xc, int yc, int st, int en, int a, int b)
{
    double t, t1, t2, step;
    int px, py, lx = 0, ly = 0, first = 1, r;
    while (en < st) en += 360;
    if (en - st >= 360 && st % 360 == 0) {
        _ellipse_full(xc, yc, a, b);
    } else {
        _setclip();
        r = a > b ? a : b;
        if (r < 1) r = 1;
        step = 1.0 / r;
        t1 = st * DEG2RAD;
        t2 = en * DEG2RAD;
        for (t = t1;; t += step) {
            if (t > t2) t = t2;
            px = xc + (int)floor(a * cos(t) + 0.5);
            py = yc - (int)floor(b * sin(t) + 0.5);
            if (first || px != lx || py != ly) _tplot(px, py);
            lx = px; ly = py; first = 0;
            if (t >= t2) break;
        }
    }
    _arc.x = xc - _vp.left;
    _arc.y = yc - _vp.top;
    _arc.xstart = _arc.x + (int)floor(a * cos(st * DEG2RAD) + 0.5);
    _arc.ystart = _arc.y - (int)floor(b * sin(st * DEG2RAD) + 0.5);
    _arc.xend = _arc.x + (int)floor(a * cos(en * DEG2RAD) + 0.5);
    _arc.yend = _arc.y - (int)floor(b * sin(en * DEG2RAD) + 0.5);
}

void circle(int x, int y, int radius)
{
    CHECKINIT
    _ellipse_full(x + _vp.left, y + _vp.top, radius, _yrad(radius));
}

void arc(int x, int y, int st, int en, int r)
{
    CHECKINIT
    _ellipse_arc(x + _vp.left, y + _vp.top, st, en, r, _yrad(r));
}

void ellipse(int x, int y, int st, int en, int xr, int yr)
{
    CHECKINIT
    _ellipse_arc(x + _vp.left, y + _vp.top, st, en, xr, yr);
}

void getarccoords(struct arccoordstype far *a) { *a = _arc; }

void fillellipse(int x, int y, int xr, int yr)
{
    long dy, b2, dx;
    int xc = x + _vp.left, yc = y + _vp.top;
    CHECKINIT
    _setclip();
    b2 = (long)yr * yr;
    for (dy = -yr; dy <= yr; dy++) {
        if (yr == 0) dx = xr;
        else dx = (long)floor((double)xr * sqrt((double)(b2 - dy * dy) / (double)b2) + 0.5);
        _fillspan((int)(xc - dx), (int)(xc + dx), (int)(yc + dy));
    }
    _ellipse_full(xc, yc, xr, yr);
}

/* wedge as polygon (centre + arc points), relative coordinates */
static void _wedge(int x, int y, int st, int en, int xr, int yr)
{
    int far *pts;
    int n = 0, i, steps;
    double t, t1, t2;
    while (en < st) en += 360;
    steps = (en - st) / 4 + 2;
    if (steps > 200) steps = 200;
    pts = (int far *)farmalloc((unsigned long)(steps + 3) * 2 * sizeof(int));
    if (!pts) { _grresult = grNoScanMem; return; }
    pts[n++] = x + _vp.left; pts[n++] = y + _vp.top;
    t1 = st * DEG2RAD; t2 = en * DEG2RAD;
    for (i = 0; i <= steps; i++) {
        t = t1 + (t2 - t1) * i / steps;
        pts[n++] = x + _vp.left + (int)floor(xr * cos(t) + 0.5);
        pts[n++] = y + _vp.top - (int)floor(yr * sin(t) + 0.5);
    }
    _polyfill(n / 2, pts);
    farfree(pts);
    _ellipse_arc(x + _vp.left, y + _vp.top, st, en, xr, yr);
    if ((en - st) % 360 != 0) {
        line(x, y, _arc.xstart, _arc.ystart);
        line(x, y, _arc.xend, _arc.yend);
    }
}

void pieslice(int x, int y, int st, int en, int r) { CHECKINIT _wedge(x, y, st, en, r, _yrad(r)); }
void sector(int x, int y, int st, int en, int xr, int yr) { CHECKINIT _wedge(x, y, st, en, xr, yr); }

/* ===================================================================== text */

static unsigned char far *_font8;          /* 8x8 font, chars 0-127 */
static unsigned char far *_font8hi;        /* 8x8 font, chars 128-255 */

#if defined(__WIN64__)
static void _getfont(void) { _font8 = _rom8x8; _font8hi = _rom8x8 + 1024; }
#else
static void _getfont(void)
{
    unsigned fseg, foff;
    if (_font8) return;
    /* INT 10h/1130h returns the font in ES:BP, so BP must be preserved by hand */
    asm push bp
    asm mov ax, 1130h
    asm mov bh, 3
    asm int 10h
    asm mov ax, bp
    asm pop bp
    asm mov foff, ax
    asm mov fseg, es
    _font8 = (unsigned char far *)MK_FP(fseg, foff);
    asm push bp
    asm mov ax, 1130h
    asm mov bh, 4
    asm int 10h
    asm mov ax, bp
    asm pop bp
    asm mov foff, ax
    asm mov fseg, es
    _font8hi = (unsigned char far *)MK_FP(fseg, foff);
    if (FP_SEG(_font8) == 0 && FP_OFF(_font8) == 0) _font8 = (unsigned char far *)MK_FP(0xF000, 0xFA6E);
    if (FP_SEG(_font8hi) == 0 && FP_OFF(_font8hi) == 0) _font8hi = *(unsigned char far * far *)MK_FP(0, 0x1F * 4);
}
#endif

/* stroked (.CHR) fonts */
struct _chrfont {
    char far *data;
    int nchars, first;
    int org_top, org_base, org_desc;
    unsigned far *offsets;
    unsigned char far *widths;
    unsigned char far *strokes;
};
static struct _chrfont _fonts[11];
static char *_fontfiles[11] = { 0, "TRIP", "LITT", "SANS", "GOTH", "SCRI", "SIMP", "TSCR", "LCOM", "EURO", "BOLD" };

static int _loadfont(int f)
{
    char name[100];
    FILE *fp;
    long len;
    char far *d;
    unsigned hdr;
    long i;
    unsigned char far *h;
    int c;
    if (_fonts[f].data) return 0;
    name[0] = 0;
    if (_grpath[0]) {
        strcpy(name, _grpath);
        if (name[strlen(name) - 1] != '\\' && name[strlen(name) - 1] != '/') strcat(name, "\\");
    }
    strcat(name, _fontfiles[f]);
    strcat(name, ".CHR");
    fp = fopen(name, "rb");
    if (!fp) {
        strcpy(name, _fontfiles[f]);
        strcat(name, ".CHR");
        fp = fopen(name, "rb");
    }
    if (!fp) return grFontNotFound;
    fseek(fp, 0L, SEEK_END);
    len = ftell(fp);
    fseek(fp, 0L, SEEK_SET);
    d = (char far *)farmalloc(len + 16);
    if (!d) { fclose(fp); return grNoFontMem; }
    for (i = 0; i < len; i++) {
        c = fgetc(fp);
        if (c == EOF) break;
        d[i] = (char)c;
    }
    fclose(fp);
    if (d[0] != 'P' || d[1] != 'K') { farfree(d); return grInvalidFont; }
    for (i = 2; i < len && d[i] != 0x1A; i++) ;
    if (i + 3 >= len) { farfree(d); return grInvalidFont; }
    hdr = (unsigned char)d[i + 1] | ((unsigned char)d[i + 2] << 8);
    h = (unsigned char far *)d + hdr;
    if (h[0] != '+') { farfree(d); return grInvalidFont; }
    _fonts[f].data = d;
    _fonts[f].nchars = h[1] | (h[2] << 8);
    _fonts[f].first = h[4];
    _fonts[f].strokes = h + (h[5] | (h[6] << 8));
    _fonts[f].org_top = (signed char)h[8];
    _fonts[f].org_base = (signed char)h[9];
    _fonts[f].org_desc = (signed char)h[10];
    _fonts[f].offsets = (unsigned far *)(h + 16);
    _fonts[f].widths = h + 16 + 2 * _fonts[f].nchars;
    return 0;
}

/* scale for stroked fonts: sizes 1..10, size 4 = natural size */
static int _smul[11] = { 1, 3, 2, 3, 1, 4, 5, 2, 5, 3, 4 };
static int _sdiv[11] = { 1, 5, 3, 4, 1, 3, 3, 1, 2, 1, 1 };

static void _scale(int *mx, int *dx, int *my, int *dy)
{
    int s = _ts.charsize;
    if (s == USER_CHAR_SIZE) { *mx = _umx; *dx = _udx; *my = _umy; *dy = _udy; return; }
    if (s < 1) s = 1;
    if (s > 10) s = 10;
    *mx = *my = _smul[s];
    *dx = *dy = _sdiv[s];
}

static int _chrwidth(unsigned char ch)
{
    struct _chrfont *f = &_fonts[_ts.font];
    int idx = ch - f->first, mx, dx, my, dy;
    if (idx < 0 || idx >= f->nchars) return 0;
    _scale(&mx, &dx, &my, &dy);
    return (int)((long)f->widths[idx] * mx / dx);
}

int textwidth(char far *s)
{
    int w = 0, sz;
    if (!_grinit) return 0;
    if (_ts.font == DEFAULT_FONT || !_fonts[_ts.font].data) {
        sz = _ts.charsize > 0 ? _ts.charsize : 1;
        return (int)_fstrlen(s) * 8 * sz;
    }
    while (*s) w += _chrwidth((unsigned char)*s++);
    return w;
}

int textheight(char far *s)
{
    int mx, dx, my, dy;
    (void)s;
    if (!_grinit) return 0;
    if (_ts.font == DEFAULT_FONT || !_fonts[_ts.font].data) return 8 * (_ts.charsize > 0 ? _ts.charsize : 1);
    _scale(&mx, &dx, &my, &dy);
    return (int)((long)(_fonts[_ts.font].org_top - _fonts[_ts.font].org_desc) * my / dy);
}

/* draw a bitmap character at absolute position (x,y) = top left */
static void _bitchar(int x, int y, unsigned char ch)
{
    unsigned char far *g;
    int r, c, sz = _ts.charsize > 0 ? _ts.charsize : 1, i, j;
    unsigned char bits;
    _getfont();
    g = ch < 128 ? _font8 + ch * 8 : _font8hi + (ch - 128) * 8;
    for (r = 0; r < 8; r++) {
        bits = g[r];
        if (!bits) continue;
        for (c = 0; c < 8; c++) {
            if (!(bits & (0x80 >> c))) continue;
            for (i = 0; i < sz; i++)
                for (j = 0; j < sz; j++) {
                    if (_ts.direction == HORIZ_DIR) _plot(x + c * sz + j, y + r * sz + i, _color, 0);
                    else _plot(x + r * sz + i, y + (7 - c) * sz + (sz - 1 - j), _color, 0);
                }
        }
    }
}

/* draw a stroked character with baseline origin at absolute (x,y); returns advance */
static int _strokechar(int x, int y, unsigned char ch)
{
    struct _chrfont *f = &_fonts[_ts.font];
    int idx = ch - f->first, mx, dx, my, dy;
    unsigned char far *p;
    int cx = 0, cy = 0;
    if (idx < 0 || idx >= f->nchars) return 0;
    _scale(&mx, &dx, &my, &dy);
    p = f->strokes + f->offsets[idx];
    for (;;) {
        int op = ((p[0] >> 7) << 1) | (p[1] >> 7);
        int sx = p[0] & 0x7F, sy = p[1] & 0x7F;
        int nx, ny;
        if (sx & 0x40) sx -= 0x80;
        if (sy & 0x40) sy -= 0x80;
        p += 2;
        if (op == 0) break;
        nx = (int)((long)sx * mx / dx);
        ny = (int)((long)sy * my / dy);
        if (op == 3) {
            if (_ts.direction == HORIZ_DIR) _aline(x + cx, y - cy, x + nx, y - ny);
            else _aline(x - cy, y - cx, x - ny, y - nx);
        }
        cx = nx; cy = ny;
    }
    return (int)((long)f->widths[idx] * mx / dx);
}

void outtextxy(int x, int y, char far *s)
{
    int w, h, ax, ay, saveStyle, saveThick;
    CHECKINIT
    _setclip();
    w = textwidth(s);
    h = textheight(s);
    ax = x + _vp.left;
    ay = y + _vp.top;
    if (_ts.direction == HORIZ_DIR) {
        if (_ts.horiz == CENTER_TEXT) ax -= w / 2;
        else if (_ts.horiz == RIGHT_TEXT) ax -= w;
        if (_ts.vert == CENTER_TEXT) ay -= h / 2;
        else if (_ts.vert == BOTTOM_TEXT) ay -= h;
    } else {
        if (_ts.horiz == CENTER_TEXT) ax -= h / 2;
        else if (_ts.horiz == RIGHT_TEXT) ax -= h;
        if (_ts.vert == CENTER_TEXT) ay += w / 2;
        else if (_ts.vert == TOP_TEXT) ay += w;
    }
    if (_ts.font == DEFAULT_FONT || !_fonts[_ts.font].data) {
        int sz = _ts.charsize > 0 ? _ts.charsize : 1;
        while (*s) {
            if (_ts.direction == HORIZ_DIR) { _bitchar(ax, ay, (unsigned char)*s); ax += 8 * sz; }
            else { ay -= 8 * sz; _bitchar(ax, ay, (unsigned char)*s); }
            s++;
        }
        return;
    }
    saveStyle = _ls.linestyle; saveThick = _ls.thickness;
    _ls.linestyle = SOLID_LINE; _ls.thickness = NORM_WIDTH;
    {
        int my, dy, mx, dx, base;
        _scale(&mx, &dx, &my, &dy);
        base = (int)((long)_fonts[_ts.font].org_top * my / dy);
        while (*s) {
            if (_ts.direction == HORIZ_DIR) ax += _strokechar(ax, ay + base, (unsigned char)*s);
            else ay -= _strokechar(ax + base, ay, (unsigned char)*s);
            s++;
        }
    }
    _ls.linestyle = saveStyle; _ls.thickness = saveThick;
}

void outtext(char far *s)
{
    CHECKINIT
    outtextxy(_cpx, _cpy, s);
    if (_ts.direction == HORIZ_DIR && _ts.horiz == LEFT_TEXT) _cpx += textwidth(s);
}

void settextstyle(int font, int direction, int charsize)
{
    int r;
    if (font < 0 || font > BOLD_FONT) { _grresult = grInvalidFontNum; return; }
    _ts.direction = direction;
    _ts.charsize = charsize;
    if (font != DEFAULT_FONT) {
        r = _loadfont(font);
        if (r) { _grresult = r; _ts.font = DEFAULT_FONT; return; }
    }
    _ts.font = font;
}

void settextjustify(int horiz, int vert)
{
    if (horiz < 0 || horiz > 2 || vert < 0 || vert > 2) { _grresult = grError; return; }
    _ts.horiz = horiz;
    _ts.vert = vert;
}

void gettextsettings(struct textsettingstype far *t) { *t = _ts; }

void setusercharsize(int multx, int divx, int multy, int divy)
{
    if (divx == 0 || divy == 0) return;
    _umx = multx; _udx = divx; _umy = multy; _udy = divy;
    _ts.charsize = USER_CHAR_SIZE;
}

int installuserfont(char far *name) { (void)name; return grError; }
int registerbgifont(void (*font)(void)) { (void)font; return 1; }
int registerfarbgifont(void far *font) { (void)font; return 1; }

/* ===================================================================== images */

static unsigned _rowbytes(int w)
{
    switch (_gm->kind) {
    case K_PLANAR: return 4 * ((w + 7) / 8);
    case K_CGA4: return (w * 2 + 7) / 8;
    case K_LINEAR: return w;
    default: return (w + 7) / 8;
    }
}

unsigned imagesize(int left, int top, int right, int bottom)
{
    unsigned long n;
    int w = right - left + 1, h = bottom - top + 1;
    if (!_grinit || w <= 0 || h <= 0) return 0;
    n = (unsigned long)_rowbytes(w) * h + 6;
    if (sizeof(unsigned) == 2 && n > 0xFFFFUL) return 0xFFFF;
    return (unsigned)n;
}

void getimage(int left, int top, int right, int bottom, void far *bitmap)
{
    unsigned short far *hdr = (unsigned short far *)bitmap;
    unsigned char far *d = (unsigned char far *)bitmap + 4;
    int w = right - left + 1, h = bottom - top + 1, x, y, pl, bpp;
    unsigned rb;
    CHECKINIT
    hdr[0] = w - 1;
    hdr[1] = h - 1;
    rb = _rowbytes(w);
    bpp = (w + 7) / 8;
    for (y = 0; y < h; y++, d += rb) {
        _fmemset(d, 0, rb);
        for (x = 0; x < w; x++) {
            unsigned c = getpixel(left + x, top + y);
            switch (_gm->kind) {
            case K_PLANAR:
                for (pl = 0; pl < 4; pl++)
                    if (c & (1 << pl)) d[pl * bpp + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7));
                break;
            case K_CGA4: d[x >> 2] |= (unsigned char)((c & 3) << (6 - 2 * (x & 3))); break;
            case K_LINEAR: d[x] = (unsigned char)c; break;
            default: if (c & 1) d[x >> 3] |= (unsigned char)(0x80 >> (x & 7)); break;
            }
        }
    }
}

void putimage(int left, int top, void far *bitmap, int op)
{
    unsigned short far *hdr = (unsigned short far *)bitmap;
    unsigned char far *d = (unsigned char far *)bitmap + 4;
    int w = hdr[0] + 1, h = hdr[1] + 1, x, y, pl, bpp, ax, ay;
    unsigned rb;
    CHECKINIT
    rb = _rowbytes(w);
    bpp = (w + 7) / 8;
    _setclip();
    for (y = 0; y < h; y++, d += rb) {
        ay = top + y + _vp.top;
        if (ay < _ct || ay > _cb) continue;
        for (x = 0; x < w; x++) {
            unsigned c = 0;
            ax = left + x + _vp.left;
            if (ax < _cl || ax > _cr) continue;
            switch (_gm->kind) {
            case K_PLANAR:
                for (pl = 0; pl < 4; pl++)
                    if (d[pl * bpp + (x >> 3)] & (0x80 >> (x & 7))) c |= 1 << pl;
                break;
            case K_CGA4: c = (d[x >> 2] >> (6 - 2 * (x & 3))) & 3; break;
            case K_LINEAR: c = d[x]; break;
            default: c = (d[x >> 3] >> (7 - (x & 7))) & 1; break;
            }
            if (op == NOT_PUT) c = ~c & _gm->maxcolor;
            _rawplot(ax, ay, c, op == NOT_PUT ? 0 : op);
        }
    }
}

/* ===================================================================== state */

void setcolor(int c) { _color = c & (_grinit ? _gm->maxcolor : 15); }
int getcolor(void) { return _color; }
int getmaxcolor(void) { return _grinit ? _gm->maxcolor : 0; }
int getmaxx(void) { return _grinit ? _gm->maxx : 0; }
int getmaxy(void) { return _grinit ? _gm->maxy : 0; }
int getbkcolor(void) { return _bkcolor; }
void setwritemode(int mode) { _wmode = mode == XOR_PUT ? XOR_PUT : COPY_PUT; }

void setlinestyle(int style, unsigned pattern, int thickness)
{
    if (style < 0 || style > USERBIT_LINE || (thickness != NORM_WIDTH && thickness != THICK_WIDTH)) { _grresult = grError; return; }
    _ls.linestyle = style;
    _ls.upattern = pattern;
    _ls.thickness = thickness;
}
void getlinesettings(struct linesettingstype far *l) { *l = _ls; }

void setfillstyle(int pattern, int color)
{
    if (pattern < 0 || pattern > USER_FILL) { _grresult = grError; return; }
    _fs.pattern = pattern;
    _fs.color = color;
}
void setfillpattern(char far *p, int color)
{
    int i;
    for (i = 0; i < 8; i++) _userpat[i] = (unsigned char)p[i];
    _fs.pattern = USER_FILL;
    _fs.color = color;
}
void getfillpattern(char far *p) { int i; for (i = 0; i < 8; i++) p[i] = (char)_userpat[i]; }
void getfillsettings(struct fillsettingstype far *f) { *f = _fs; }

void setviewport(int left, int top, int right, int bottom, int clip)
{
    CHECKINIT
    if (left < 0 || top < 0 || right > _gm->maxx || bottom > _gm->maxy || left > right || top > bottom) { _grresult = grError; return; }
    _vp.left = left; _vp.top = top; _vp.right = right; _vp.bottom = bottom; _vp.clip = clip;
    _cpx = _cpy = 0;
}
void getviewsettings(struct viewporttype far *v) { *v = _vp; }

void clearviewport(void)
{
    int y, savepat = _fs.pattern, savecol = _fs.color;
    CHECKINIT
    _fs.pattern = EMPTY_FILL;
    _cl = _vp.left; _cr = _vp.right; _ct = _vp.top; _cb = _vp.bottom;
    for (y = _vp.top; y <= _vp.bottom; y++) _fillspan(_vp.left, _vp.right, y);
    _fs.pattern = savepat; _fs.color = savecol;
    _cpx = _cpy = 0;
}

void cleardevice(void)
{
    struct viewporttype v = _vp;
    CHECKINIT
    _vp.left = 0; _vp.top = 0; _vp.right = _gm->maxx; _vp.bottom = _gm->maxy;
    clearviewport();
    _vp = v;
    _cpx = _cpy = 0;
}

void getaspectratio(int far *xasp, int far *yasp) { *xasp = _xasp; *yasp = _yasp; }
void setaspectratio(int xasp, int yasp) { if (xasp > 0 && yasp > 0) { _xasp = xasp; _yasp = yasp; } }

/* ----- palette */
void setpalette(int colornum, int color)
{
    CHECKINIT
    if (colornum < 0 || colornum > 15) { _grresult = grError; return; }
    if (_gm->kind == K_CGA4 || _gm->kind == K_CGA2) {
#if defined(__WIN64__)
        if (colornum == 0) _cgabg = color & 15;
#else
        if (colornum == 0) { _BX = color & 15; _AH = 0x0B; __int__(0x10); }
#endif
        _pal.colors[colornum] = (signed char)color;
        return;
    }
    _pal.colors[colornum] = (signed char)color;
#if defined(__WIN64__)
    _palreg[colornum] = (unsigned char)(color & 63);
#else
    _BL = colornum;
    _BH = color;
    _AX = 0x1000;
    __int__(0x10);
#endif
}

void setallpalette(struct palettetype far *p)
{
    int i;
    CHECKINIT
    for (i = 0; i < p->size && i < 16; i++)
        if (p->colors[i] != -1) setpalette(i, p->colors[i]);
}

void getpalette(struct palettetype far *p) { *p = _pal; }
int getpalettesize(void) { return _grinit ? (_gm->maxcolor < 16 ? _gm->maxcolor + 1 : 16) : 0; }
struct palettetype *getdefaultpalette(void) { return &_egadefault; }

void setrgbpalette(int colornum, int red, int green, int blue)
{
    CHECKINIT
#if defined(__WIN64__)
    colornum &= 255;
    _dac[colornum][0] = (unsigned char)(((red >> 2) & 63) * 255 / 63);
    _dac[colornum][1] = (unsigned char)(((green >> 2) & 63) * 255 / 63);
    _dac[colornum][2] = (unsigned char)(((blue >> 2) & 63) * 255 / 63);
#else
    _BX = colornum;
    _DH = red >> 2;
    _CH = green >> 2;
    _CL = blue >> 2;
    _AX = 0x1010;
    __int__(0x10);
#endif
}

void setbkcolor(int color)
{
    CHECKINIT
    _bkcolor = color;
    if (_gm->kind == K_PLANAR) setpalette(0, _egadefault.colors[color & 15]);
    else if (_gm->kind == K_CGA4 || _gm->kind == K_CGA2) setpalette(0, color);
}

/* ----- pages */
void setactivepage(int page)
{
    CHECKINIT
    if (page < 0 || page >= _gm->pages) return;
#if defined(__WIN64__)
    _fbofs = page * _fbpage;
#else
    _pageofs = page * _gm->pagesize;
#endif
}

void setvisualpage(int page)
{
    CHECKINIT
    if (page < 0 || page >= _gm->pages) return;
#if defined(__WIN64__)
    _visual = page;
#else
    _AL = page;
    _AH = 5;
    __int__(0x10);
#endif
}

/* ===================================================================== modes and drivers */

static struct _grmode *_findmode(int driver, int mode)
{
    struct _grmode *m;
    for (m = _grmodes; m->driver != -99; m++)
        if (m->driver == driver && m->mode == mode) return m;
    return 0;
}

void getmoderange(int driver, int far *lo, int far *hi)
{
    struct _grmode *m;
    int l = -1, h = -1;
    if (driver == CURRENT_DRIVER) driver = _grdriver;
    for (m = _grmodes; m->driver != -99; m++)
        if (m->driver == driver) { if (l < 0 || m->mode < l) l = m->mode; if (m->mode > h) h = m->mode; }
    *lo = l;
    *hi = h;
}

int getmaxmode(void)
{
    int lo, hi;
    getmoderange(_grdriver, (int far *)&lo, (int far *)&hi);
    return hi;
}

char *getmodename(int mode)
{
    struct _grmode *m = _findmode(_grdriver, mode);
    return m ? m->name : "";
}

char *getdrivername(void)
{
    switch (_grdriver) {
    case CGA: return "CGA";
    case MCGA: return "CGA";
    case EGA: case EGA64: case EGAMONO: case VGA: return "EGAVGA";
    case USER256: return "SVGA256";
    }
    return "";
}

int getgraphmode(void) { return _grmodeno; }

#if defined(__WIN64__)
void detectgraph(int far *driver, int far *mode) { *driver = VGA; *mode = VGAHI; }
#else
void detectgraph(int far *driver, int far *mode)
{
    unsigned ax, bx;
    /* VGA / MCGA: display combination code */
    _AX = 0x1A00;
    __int__(0x10);
    ax = _AX;
    bx = _BX;
    if ((ax & 0xFF) == 0x1A) {
        bx &= 0xFF;
        if (bx == 7 || bx == 8) { *driver = VGA; *mode = VGAHI; return; }
        if (bx == 0x0B || bx == 0x0C) { *driver = MCGA; *mode = MCGAHI; return; }
        if (bx == 4 || bx == 5) { *driver = EGA; *mode = EGAHI; return; }
        if (bx == 2) { *driver = CGA; *mode = CGAHI; return; }
    }
    /* EGA */
    _BX = 0xFF10;
    _AH = 0x12;
    __int__(0x10);
    bx = _BX;
    if ((bx >> 8) != 0xFF) {
        if ((bx >> 8) == 1) { *driver = EGAMONO; *mode = EGAMONOHI; return; }
        if ((bx & 0xFF) == 0) { *driver = EGA64; *mode = EGA64HI; return; }
        *driver = EGA; *mode = EGAHI;
        return;
    }
    /* CGA if the BIOS reports a colour adapter */
    _AH = 0x0F;
    __int__(0x10);
    ax = _AX;
    if ((ax & 0xFF) != 7) { *driver = CGA; *mode = CGAHI; return; }
    *driver = grNotDetected;
    _grresult = grNotDetected;
}
#endif

void graphdefaults(void)
{
    if (!_gm) return;
    _vp.left = 0; _vp.top = 0; _vp.right = _gm->maxx; _vp.bottom = _gm->maxy; _vp.clip = 1;
    _cpx = _cpy = 0;
    _color = _gm->maxcolor;
    _bkcolor = 0;
    _wmode = COPY_PUT;
    _ls.linestyle = SOLID_LINE; _ls.upattern = 0xFFFF; _ls.thickness = NORM_WIDTH;
    _fs.pattern = SOLID_FILL; _fs.color = _gm->maxcolor;
    memset(_userpat, 0xFF, 8);
    _ts.font = DEFAULT_FONT; _ts.direction = HORIZ_DIR; _ts.charsize = 1; _ts.horiz = LEFT_TEXT; _ts.vert = TOP_TEXT;
    _xasp = _gm->xasp; _yasp = _gm->yasp;
#if defined(__WIN64__)
    _fbofs = 0;
#else
    _pageofs = 0;
#endif
    if (_gm->kind == K_PLANAR) {
        int i;
        _pal = _egadefault;
        if (_gm->maxcolor < 15) _pal.size = (unsigned char)(_gm->maxcolor + 1);
        for (i = 0; i < 16; i++) {
            unsigned char c = (unsigned char)_egadefault.colors[i];   /* compute before loading registers */
#if defined(__WIN64__)
            _palreg[i] = c;
#else
            _BL = i; _BH = c; _AX = 0x1000; __int__(0x10);
#endif
        }
    } else {
        int i;
        _pal.size = (unsigned char)(_gm->maxcolor < 15 ? _gm->maxcolor + 1 : 16);
        for (i = 0; i < 16; i++) _pal.colors[i] = (signed char)i;
    }
    if (_gm->kind == K_CGA4) {
        /* CGAC0..3 select palette and intensity */
        int pnum = _gm->mode & 3;
#if defined(__WIN64__)
        _cgapal = pnum & 1;
        _cgaint = (pnum & 2) ? 1 : 0;
        _cgabg = 0;
#else
        _BX = 0x0100 | (pnum & 1);
        _AH = 0x0B;
        __int__(0x10);
        _BX = (pnum & 2) ? 0x10 : 0;
        _AH = 0x0B;
        __int__(0x10);
#endif
    }
}

#if defined(__WIN64__)
static int _setbiosmode(struct _grmode *m)
{
    if (!_setmodefb(m)) return 0;
    _winopen();
    return 1;
}
#else
static int _setbiosmode(struct _grmode *m)
{
    unsigned ax;
    _AL = m->biosmode;
    _AH = 0;
    __int__(0x10);
    _AH = 0x0F;
    __int__(0x10);
    ax = _AX;
    return (ax & 0x7F) == m->biosmode;
}
#endif

void initgraph(int far *driver, int far *mode, char far *path)
{
    struct _grmode *m;
    unsigned ax;
    int d = *driver, md = *mode;
    _grresult = grOk;
    _fstrncpy((char far *)_grpath, path ? path : (char far *)"", sizeof(_grpath) - 1);
    if (d == DETECT) {
        int dd, mm;
        detectgraph((int far *)&dd, (int far *)&mm);
        if (dd < 0) { *driver = grNotDetected; _grresult = grNotDetected; return; }
        d = dd; md = mm;
    }
    if (d == USER256 && !_gruserdrv) { *driver = grInvalidDriver; _grresult = grInvalidDriver; return; }
    m = _findmode(d, md);
    if (!m) {
        if (!_findmode(d, 0)) { *driver = grInvalidDriver; _grresult = grInvalidDriver; return; }
        *driver = grInvalidMode;
        _grresult = grInvalidMode;
        return;
    }
    if (_groldmode < 0) {
#if defined(__WIN64__)
        ax = 3;
#else
        _AH = 0x0F;
        __int__(0x10);
        ax = _AX;
#endif
        _groldmode = ax & 0x7F;
    }
    if (!_setbiosmode(m)) { *driver = grNotDetected; _grresult = grNotDetected; return; }
    _gm = m;
    _grdriver = d;
    _grmodeno = md;
    _grinit = 1;
    *driver = d;
    *mode = md;
    graphdefaults();
}

void setgraphmode(int mode)
{
    struct _grmode *m = _findmode(_grdriver, mode);
    if (!m) { _grresult = grInvalidMode; return; }
    _setbiosmode(m);
    _gm = m;
    _grmodeno = mode;
    _grinit = 1;
    graphdefaults();
}

void restorecrtmode(void)
{
    if (_groldmode < 0) return;
#if defined(__WIN64__)
    {
        char *e = getenv("RETROC_BGI_DUMP");
        if (e && *e && _grinit) _savebmp(e);
    }
    _winclose();
#else
    _AL = _groldmode;
    _AH = 0;
    __int__(0x10);
#endif
}

void closegraph(void)
{
    int i;
    restorecrtmode();
    _groldmode = -1;
    _grinit = 0;
    for (i = 0; i < 11; i++) if (_fonts[i].data) { farfree(_fonts[i].data); _fonts[i].data = 0; }
}

int graphresult(void)
{
    int r = _grresult;
    _grresult = grOk;
    return r;
}

char *grapherrormsg(int code)
{
    switch (code) {
    case grOk: return "No error";
    case grNoInitGraph: return "(BGI) graphics not installed";
    case grNotDetected: return "Graphics hardware not detected";
    case grFileNotFound: return "Device driver file not found";
    case grInvalidDriver: return "Invalid device driver file";
    case grNoLoadMem: return "Not enough memory to load driver";
    case grNoScanMem: return "Out of memory in scan fill";
    case grNoFloodMem: return "Out of memory in flood fill";
    case grFontNotFound: return "Font file not found";
    case grNoFontMem: return "Not enough memory to load font";
    case grInvalidMode: return "Invalid graphics mode for selected driver";
    case grError: return "Graphics error";
    case grIOerror: return "Graphics I/O error";
    case grInvalidFont: return "Invalid font file";
    case grInvalidFontNum: return "Invalid font number";
    case grInvalidVersion: return "Invalid File Version Number";
    }
    return "Graphics error";
}

int installuserdriver(char far *name, int huge (*detect)(void))
{
    char n[16];
    int i;
    (void)detect;
    for (i = 0; i < 15 && name[i] && name[i] != '.'; i++) n[i] = (char)(name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i]);
    n[i] = 0;
    if (!strcmp(n, "SVGA256") || !strcmp(n, "VGA256") || !strcmp(n, "BGI256") || !strcmp(n, "MCGA256") ||
        !strcmp(n, "MODE13") || !strcmp(n, "VESA256") || !strcmp(n, "SVGA")) {
        _gruserdrv = 1;
        return USER256;
    }
    _grresult = grFileNotFound;
    return grError;
}

int registerbgidriver(void (*driver)(void)) { (void)driver; return 1; }
int registerfarbgidriver(void far *driver) { (void)driver; return 1; }
unsigned setgraphbufsize(unsigned bufsize) { (void)bufsize; return 4096; }
void far *_graphgetmem(unsigned size) { return farmalloc(size); }
void _graphfreemem(void far *ptr, unsigned size) { (void)size; farfree(ptr); }

/* driver/font symbols for programs that link them with registerbgidriver() */
void CGA_driver(void) { }
void EGAVGA_driver(void) { }
void IBM8514_driver(void) { }
void Herc_driver(void) { }
void ATT_driver(void) { }
void PC3270_driver(void) { }
void triplex_font(void) { }
void small_font(void) { }
void sansserif_font(void) { }
void gothic_font(void) { }
int far CGA_driver_far[1];
int far EGAVGA_driver_far[1];
int far triplex_font_far[1];
int far small_font_far[1];
int far sansserif_font_far[1];
int far gothic_font_far[1];

