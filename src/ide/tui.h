// tui.h - text-mode user interface core: screen buffer, events, terminal backends
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <functional>

namespace tui {

// ---------------------------------------------------------------- geometry
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    Rect() {}
    Rect(int x_, int y_, int w_, int h_) : x(x_), y(y_), w(w_), h(h_) {}
    bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    int right() const { return x + w; }
    int bottom() const { return y + h; }
    Rect inset(int d) const { return Rect(x + d, y + d, w - 2 * d, h - 2 * d); }
    bool operator==(const Rect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

// ---------------------------------------------------------------- screen
// Characters are code page 437 bytes; attributes are PC text attributes (bg << 4 | fg).
struct Cell {
    uint8_t ch = ' ';
    uint8_t attr = 0x07;
    bool operator==(const Cell& o) const { return ch == o.ch && attr == o.attr; }
    bool operator!=(const Cell& o) const { return !(*this == o); }
};

namespace box {
    enum : uint8_t {
        DTL = 0xC9, DTR = 0xBB, DBL = 0xC8, DBR = 0xBC, DH = 0xCD, DV = 0xBA,
        STL = 0xDA, STR = 0xBF, SBL = 0xC0, SBR = 0xD9, SH = 0xC4, SV = 0xB3,
        LT = 0xC3, RT = 0xB4, LTD = 0xC7, RTD = 0xB6,
        SHADE1 = 0xB0, SHADE2 = 0xB1, SHADE3 = 0xB2, BLOCK = 0xDB, SQUARE = 0xFE,
        UP = 0x1E, DOWN = 0x1F, LEFT = 0x11, RIGHT = 0x10, ARROWUP = 0x18, UPDOWN = 0x12,
        DOT = 0xF9, CHECK = 0xFB, MENU = 0xF0, BULLET = 0x07
    };
}

class Screen {
public:
    int w = 80, h = 25;
    std::vector<Cell> cells;
    int curX = 0, curY = 0;
    bool curVisible = false;
    bool curBig = false;          // block cursor (overwrite mode)
    std::vector<Rect> clips;

    void resize(int nw, int nh) { w = nw; h = nh; cells.assign((size_t)w * h, Cell()); clips.clear(); }
    Cell* at(int x, int y) { return &cells[(size_t)y * w + x]; }
    const Cell* at(int x, int y) const { return &cells[(size_t)y * w + x]; }
    bool visible(int x, int y) const {
        if (x < 0 || y < 0 || x >= w || y >= h) return false;
        if (!clips.empty() && !clips.back().contains(x, y)) return false;
        return true;
    }
    void put(int x, int y, uint8_t ch, uint8_t attr) { if (visible(x, y)) { Cell* c = at(x, y); c->ch = ch; c->attr = attr; } }
    void putAttr(int x, int y, uint8_t attr) { if (visible(x, y)) at(x, y)->attr = attr; }
    void fill(const Rect& r, uint8_t ch, uint8_t attr) {
        for (int y = r.y; y < r.bottom(); y++) for (int x = r.x; x < r.right(); x++) put(x, y, ch, attr);
    }
    // text; returns columns written
    int text(int x, int y, const std::string& s, uint8_t attr, int maxw = 10000) {
        int n = 0;
        for (size_t i = 0; i < s.size() && n < maxw; i++, n++) put(x + n, y, (uint8_t)s[i], attr);
        return n;
    }
    // text where "~x~" marks a hotkey letter shown with hotAttr
    int hotText(int x, int y, const std::string& s, uint8_t attr, uint8_t hotAttr, int maxw = 10000) {
        int n = 0;
        bool hot = false;
        for (size_t i = 0; i < s.size() && n < maxw; i++) {
            if (s[i] == '~') { hot = !hot; continue; }
            put(x + n, y, (uint8_t)s[i], hot ? hotAttr : attr);
            n++;
        }
        return n;
    }
    void frame(const Rect& r, uint8_t attr, bool dbl) {
        uint8_t tl = dbl ? box::DTL : box::STL, tr = dbl ? box::DTR : box::STR, bl = dbl ? box::DBL : box::SBL,
                br = dbl ? box::DBR : box::SBR, hz = dbl ? box::DH : box::SH, vt = dbl ? box::DV : box::SV;
        for (int x = r.x + 1; x < r.right() - 1; x++) { put(x, r.y, hz, attr); put(x, r.bottom() - 1, hz, attr); }
        for (int y = r.y + 1; y < r.bottom() - 1; y++) { put(r.x, y, vt, attr); put(r.right() - 1, y, vt, attr); }
        put(r.x, r.y, tl, attr); put(r.right() - 1, r.y, tr, attr);
        put(r.x, r.bottom() - 1, bl, attr); put(r.right() - 1, r.bottom() - 1, br, attr);
    }
    // drop shadow (2 columns right, 1 row below)
    void shadow(const Rect& r) {
        for (int y = r.y + 1; y <= r.bottom(); y++)
            for (int x = r.right(); x < r.right() + 2; x++) if (visible(x, y)) at(x, y)->attr = 0x08;
        for (int x = r.x + 2; x < r.right(); x++) if (visible(x, r.bottom())) at(x, r.bottom())->attr = 0x08;
    }
    void pushClip(const Rect& r) {
        Rect c = r;
        if (!clips.empty()) {
            const Rect& p = clips.back();
            int x1 = std::max(c.x, p.x), y1 = std::max(c.y, p.y);
            int x2 = std::min(c.right(), p.right()), y2 = std::min(c.bottom(), p.bottom());
            c = Rect(x1, y1, std::max(0, x2 - x1), std::max(0, y2 - y1));
        }
        clips.push_back(c);
    }
    void popClip() { clips.pop_back(); }
    void setCursor(int x, int y, bool big = false) { curX = x; curY = y; curVisible = true; curBig = big; }
    void hideCursor() { curVisible = false; }
};

// ---------------------------------------------------------------- events
enum Key {
    K_NONE = 0, K_BS = 8, K_TAB = 9, K_ENTER = 13, K_ESC = 27,
    K_UP = 0x1000, K_DOWN, K_LEFT, K_RIGHT, K_HOME, K_END, K_PGUP, K_PGDN, K_INS, K_DEL,
    K_F1, K_F2, K_F3, K_F4, K_F5, K_F6, K_F7, K_F8, K_F9, K_F10, K_F11, K_F12, K_BREAK
};
enum Mods { M_SHIFT = 1, M_CTRL = 2, M_ALT = 4 };

struct Event {
    enum Type { NONE, KEY, MOUSE, RESIZE, IDLE } type = NONE;
    // keys: printable characters and Ctrl/Alt+letter use the (uppercase for Ctrl/Alt) character code
    int key = 0;
    int mods = 0;
    // mouse
    int mx = 0, my = 0;
    bool down = false, up = false, move = false, dbl = false, right = false;
    int wheel = 0;
    bool buttonHeld = false;
    bool isKey(int k, int m = 0) const { return type == KEY && key == k && mods == m; }
};

// ---------------------------------------------------------------- terminals
class Terminal {
public:
    virtual ~Terminal() {}
    virtual void init() = 0;
    virtual void shutdown() = 0;
    virtual void getSize(int* w, int* h) = 0;
    virtual void present(const Screen& s) = 0;
    // wait up to timeoutMs (-1 forever) for an event
    virtual Event poll(int timeoutMs) = 0;
    // run a program in the "user screen" (the console the IDE was started from); returns exit code
    virtual int runProgram(const std::string& cmdline, const std::string& dir, std::string* error) = 0;
    // show the user screen until a key is pressed
    virtual void showUserScreen() = 0;
    // hand the console to a program being debugged (true) or take it back for the IDE (false)
    virtual void userMode(bool on) { (void)on; }
    // clipboard (system clipboard where available)
    virtual bool setClipboard(const std::string& s) { (void)s; return false; }
    virtual bool getClipboard(std::string* s) { (void)s; return false; }
    virtual bool isScripted() const { return false; }
};

Terminal* createTerminal();                 // native terminal (Win32 console or POSIX tty)
Terminal* createScriptTerminal(const std::string& scriptFile, int w, int h);   // automated testing

// CP437 <-> Unicode
uint16_t cp437ToUnicode(uint8_t c);
uint8_t unicodeToCp437(uint32_t u);
std::string cp437ToUtf8(const std::string& s);
std::string utf8ToCp437(const std::string& s);

// run a command, capturing its output (stdout + stderr); returns exit code, -1 if it could not start
int runCapture(const std::string& cmdline, const std::string& dir, std::string* output);

std::string keyName(const Event& e);

} // namespace tui
