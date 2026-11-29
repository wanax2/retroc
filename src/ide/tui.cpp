// tui.cpp - terminal backends (Win32 console, POSIX tty, scripted) and helpers
#include "tui.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <algorithm>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <signal.h>
#endif

namespace tui {

// ---------------------------------------------------------------- code page 437
static const uint16_t kCp437[256] = {
    0x0000, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640, 0x266A, 0x266B, 0x263C,
    0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191, 0x2193, 0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC,
    0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027, 0x0028, 0x0029, 0x002A, 0x002B, 0x002C, 0x002D, 0x002E, 0x002F,
    0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036, 0x0037, 0x0038, 0x0039, 0x003A, 0x003B, 0x003C, 0x003D, 0x003E, 0x003F,
    0x0040, 0x0041, 0x0042, 0x0043, 0x0044, 0x0045, 0x0046, 0x0047, 0x0048, 0x0049, 0x004A, 0x004B, 0x004C, 0x004D, 0x004E, 0x004F,
    0x0050, 0x0051, 0x0052, 0x0053, 0x0054, 0x0055, 0x0056, 0x0057, 0x0058, 0x0059, 0x005A, 0x005B, 0x005C, 0x005D, 0x005E, 0x005F,
    0x0060, 0x0061, 0x0062, 0x0063, 0x0064, 0x0065, 0x0066, 0x0067, 0x0068, 0x0069, 0x006A, 0x006B, 0x006C, 0x006D, 0x006E, 0x006F,
    0x0070, 0x0071, 0x0072, 0x0073, 0x0074, 0x0075, 0x0076, 0x0077, 0x0078, 0x0079, 0x007A, 0x007B, 0x007C, 0x007D, 0x007E, 0x2302,
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0};

uint16_t cp437ToUnicode(uint8_t c) { return c == 0 ? 0x20 : kCp437[c]; }
uint8_t unicodeToCp437(uint32_t u) {
    if (u < 0x80) return (uint8_t)u;
    for (int i = 0x80; i < 256; i++) if (kCp437[i] == u) return (uint8_t)i;
    return '?';
}
static void appendUtf8(std::string& o, uint32_t u) {
    if (u < 0x80) o += (char)u;
    else if (u < 0x800) { o += (char)(0xC0 | (u >> 6)); o += (char)(0x80 | (u & 0x3F)); }
    else { o += (char)(0xE0 | (u >> 12)); o += (char)(0x80 | ((u >> 6) & 0x3F)); o += (char)(0x80 | (u & 0x3F)); }
}
std::string cp437ToUtf8(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '\n' || c == '\r' || c == '\t') { o += (char)c; continue; }
        appendUtf8(o, cp437ToUnicode(c));
    }
    return o;
}
std::string utf8ToCp437(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        uint32_t u;
        if (c < 0x80) { u = c; i++; }
        else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) { u = ((c & 0x1F) << 6) | (s[i + 1] & 0x3F); i += 2; }
        else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) { u = ((c & 0x0F) << 12) | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F); i += 3; }
        else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) { u = '?'; i += 4; }
        else { u = c; i++; }      // not UTF-8: keep the byte
        o += (char)(u < 0x80 ? u : (u < 0x100 && !(c & 0x80) ? u : unicodeToCp437(u)));
    }
    return o;
}

std::string keyName(const Event& e) {
    std::string s;
    if (e.mods & M_CTRL) s += "Ctrl+";
    if (e.mods & M_ALT) s += "Alt+";
    if (e.mods & M_SHIFT) s += "Shift+";
    static const char* names[] = {"Up", "Down", "Left", "Right", "Home", "End", "PgUp", "PgDn", "Ins", "Del",
                                  "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "Break"};
    if (e.key >= K_UP && e.key <= K_BREAK) s += names[e.key - K_UP];
    else if (e.key == K_ENTER) s += "Enter";
    else if (e.key == K_ESC) s += "Esc";
    else if (e.key == K_TAB) s += "Tab";
    else if (e.key == K_BS) s += "Backspace";
    else s += (char)e.key;
    return s;
}

// parse a key name like "Ctrl+F9", "Alt+X", "Enter", "a"
static bool parseKey(std::string s, Event& e) {
    e = Event();
    e.type = Event::KEY;
    for (;;) {
        if (s.compare(0, 5, "Ctrl+") == 0 && s.size() > 5) { e.mods |= M_CTRL; s = s.substr(5); continue; }
        if (s.compare(0, 4, "Alt+") == 0 && s.size() > 4) { e.mods |= M_ALT; s = s.substr(4); continue; }
        if (s.compare(0, 6, "Shift+") == 0 && s.size() > 6) { e.mods |= M_SHIFT; s = s.substr(6); continue; }
        break;
    }
    static const char* names[] = {"Up", "Down", "Left", "Right", "Home", "End", "PgUp", "PgDn", "Ins", "Del",
                                  "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "Break", nullptr};
    for (int i = 0; names[i]; i++) if (s == names[i]) { e.key = K_UP + i; return true; }
    if (s == "Enter") { e.key = K_ENTER; return true; }
    if (s == "Esc") { e.key = K_ESC; return true; }
    if (s == "Tab") { e.key = K_TAB; return true; }
    if (s == "Backspace" || s == "BS") { e.key = K_BS; return true; }
    if (s == "Space") { e.key = ' '; return true; }
    if (s.size() == 1) {
        e.key = (unsigned char)s[0];
        if (e.mods & (M_CTRL | M_ALT)) e.key = toupper(e.key);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- process helpers
#ifdef _WIN32
static std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
int runCapture(const std::string& cmdline, const std::string& dir, std::string* output) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION pi{};
    std::wstring cl = widen(cmdline);
    std::wstring wd = widen(dir);
    BOOL ok = CreateProcessW(nullptr, &cl[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.empty() ? nullptr : wd.c_str(), &si, &pi);
    CloseHandle(wr);
    if (!ok) { CloseHandle(rd); return -1; }
    char buf[4096];
    DWORD n;
    while (ReadFile(rd, buf, sizeof buf, &n, nullptr) && n > 0) output->append(buf, n);
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)code;
}
#else
int runCapture(const std::string& cmdline, const std::string& dir, std::string* output) {
    std::string cmd = (dir.empty() ? "" : "cd '" + dir + "' && ") + cmdline + " 2>&1";
    FILE* f = popen(cmd.c_str(), "r");
    if (!f) return -1;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) output->append(buf, n);
    int st = pclose(f);
    if (WIFEXITED(st)) return WEXITSTATUS(st);
    return -1;
}
#endif

// ---------------------------------------------------------------- scripted terminal (tests)
class ScriptTerminal : public Terminal {
    std::vector<std::string> lines;
    size_t li = 0;
    std::vector<Event> pending;
    Screen last;
    int w, h;
    std::string userScreen;
    std::string clip;
public:
    ScriptTerminal(const std::string& file, int w_, int h_) : w(w_), h(h_) {
        std::ifstream in(file);
        std::string l;
        while (std::getline(in, l)) { if (!l.empty() && l.back() == '\r') l.pop_back(); lines.push_back(l); }
    }
    bool isScripted() const override { return true; }
    void init() override {}
    void shutdown() override {}
    void getSize(int* pw, int* ph) override { *pw = w; *ph = h; }
    void present(const Screen& s) override { last = s; }
    void dump(const std::string& path) {
        FILE* f = fopen(path.c_str(), "wb");
        if (!f) return;
        unsigned char hdr[6] = {(unsigned char)last.w, (unsigned char)(last.w >> 8), (unsigned char)last.h, (unsigned char)(last.h >> 8),
                                (unsigned char)(last.curVisible ? last.curX : 255), (unsigned char)(last.curVisible ? last.curY : 255)};
        fwrite(hdr, 1, 6, f);
        for (auto& c : last.cells) { fputc(c.ch, f); fputc(c.attr, f); }
        fclose(f);
        // also a plain text version
        FILE* t = fopen((path + ".txt").c_str(), "w");
        if (t) {
            for (int y = 0; y < last.h; y++) {
                std::string row;
                for (int x = 0; x < last.w; x++) row += (char)last.at(x, y)->ch;
                fputs(cp437ToUtf8(row).c_str(), t);
                fputc('\n', t);
            }
            fclose(t);
        }
    }
    Event poll(int timeoutMs) override {
        (void)timeoutMs;
        for (;;) {
            if (!pending.empty()) { Event e = pending.front(); pending.erase(pending.begin()); return e; }
            if (li >= lines.size()) { fflush(stdout); std::exit(0); }
            std::string l = lines[li++];
            if (l.empty() || l[0] == '#') continue;
            std::string cmd = l.substr(0, l.find(' '));
            std::string arg = l.size() > cmd.size() + 1 ? l.substr(cmd.size() + 1) : "";
            if (cmd == "key") {
                std::istringstream ss(arg);
                std::string k;
                while (ss >> k) { Event e; if (parseKey(k, e)) pending.push_back(e); else fprintf(stderr, "script: bad key %s\n", k.c_str()); }
            } else if (cmd == "type") {
                for (char c : arg) { Event e; e.type = Event::KEY; e.key = (unsigned char)c; pending.push_back(e); }
            } else if (cmd == "typeln") {
                for (char c : arg) { Event e; e.type = Event::KEY; e.key = (unsigned char)c; pending.push_back(e); }
                Event e; e.type = Event::KEY; e.key = K_ENTER; pending.push_back(e);
            } else if (cmd == "click" || cmd == "dclick" || cmd == "rclick") {
                int x, y;
                sscanf(arg.c_str(), "%d %d", &x, &y);
                Event d; d.type = Event::MOUSE; d.mx = x; d.my = y; d.down = true; d.buttonHeld = true; d.right = cmd == "rclick";
                d.dbl = cmd == "dclick";
                Event u = d; u.down = false; u.up = true; u.buttonHeld = false; u.dbl = false;
                pending.push_back(d); pending.push_back(u);
            } else if (cmd == "drag") {
                int x1, y1, x2, y2;
                sscanf(arg.c_str(), "%d %d %d %d", &x1, &y1, &x2, &y2);
                Event d; d.type = Event::MOUSE; d.mx = x1; d.my = y1; d.down = true; d.buttonHeld = true;
                Event m = d; m.down = false; m.move = true; m.mx = x2; m.my = y2;
                Event u = m; u.move = false; u.up = true; u.buttonHeld = false;
                pending.push_back(d); pending.push_back(m); pending.push_back(u);
            } else if (cmd == "wheel") {
                int x, y, d;
                sscanf(arg.c_str(), "%d %d %d", &x, &y, &d);
                Event e; e.type = Event::MOUSE; e.mx = x; e.my = y; e.wheel = d; pending.push_back(e);
            } else if (cmd == "shot") {
                Event e; e.type = Event::IDLE; pending.push_back(e);   // let the app redraw first
                lines.insert(lines.begin() + li, "__dump " + arg);
            } else if (cmd == "__dump") {
                dump(arg);
            } else if (cmd == "resize") {
                sscanf(arg.c_str(), "%d %d", &w, &h);
                Event e; e.type = Event::RESIZE; pending.push_back(e);
            } else if (cmd == "idle") {
                Event e; e.type = Event::IDLE; pending.push_back(e);
            } else if (cmd == "echo") {
                fprintf(stderr, "%s\n", arg.c_str());
            } else fprintf(stderr, "script: unknown command %s\n", cmd.c_str());
        }
    }
    int runProgram(const std::string& cmdline, const std::string& dir, std::string* error) override {
        std::string out;
        int r = runCapture(cmdline, dir, &out);
        if (r < 0) { if (error) *error = "cannot run " + cmdline; return -1; }
        userScreen += out;
        FILE* f = fopen("userscreen.txt", "w");
        if (f) { fputs(userScreen.c_str(), f); fclose(f); }
        return r;
    }
    void showUserScreen() override {}
    bool setClipboard(const std::string& s) override { clip = s; return true; }
    bool getClipboard(std::string* s) override { *s = clip; return true; }
};

Terminal* createScriptTerminal(const std::string& scriptFile, int w, int h) { return new ScriptTerminal(scriptFile, w, h); }

#ifdef _WIN32
// ---------------------------------------------------------------- Win32 console
class Win32Terminal : public Terminal {
    HANDLE hIn = INVALID_HANDLE_VALUE, hOrig = INVALID_HANDLE_VALUE, hIde = INVALID_HANDLE_VALUE;
    DWORD origInMode = 0, origOutMode = 0;
    int w = 80, h = 25;
    std::vector<CHAR_INFO> buf;
    bool lastLeft = false, lastRight = false;
    std::vector<Event> queue;
public:
    void init() override {
        hIn = GetStdHandle(STD_INPUT_HANDLE);
        hOrig = GetStdHandle(STD_OUTPUT_HANDLE);
        GetConsoleMode(hIn, &origInMode);
        GetConsoleMode(hOrig, &origOutMode);
        CONSOLE_SCREEN_BUFFER_INFO bi;
        if (GetConsoleScreenBufferInfo(hOrig, &bi)) {
            w = bi.srWindow.Right - bi.srWindow.Left + 1;
            h = bi.srWindow.Bottom - bi.srWindow.Top + 1;
        }
        hIde = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, 0, nullptr, CONSOLE_TEXTMODE_BUFFER, nullptr);
        COORD sz{(SHORT)w, (SHORT)h};
        SetConsoleScreenBufferSize(hIde, sz);
        SetConsoleActiveScreenBuffer(hIde);
        SetConsoleMode(hIn, ENABLE_EXTENDED_FLAGS | ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT);
        SetConsoleTitleA("RetroC IDE");
    }
    void shutdown() override {
        SetConsoleActiveScreenBuffer(hOrig);
        SetConsoleMode(hIn, origInMode);
        if (hIde != INVALID_HANDLE_VALUE) CloseHandle(hIde);
    }
    void getSize(int* pw, int* ph) override {
        CONSOLE_SCREEN_BUFFER_INFO bi;
        if (GetConsoleScreenBufferInfo(hIde, &bi)) {
            int nw = bi.srWindow.Right - bi.srWindow.Left + 1, nh = bi.srWindow.Bottom - bi.srWindow.Top + 1;
            if (nw != bi.dwSize.X || nh != bi.dwSize.Y) {
                COORD sz{(SHORT)nw, (SHORT)nh};
                SetConsoleScreenBufferSize(hIde, sz);
            }
            w = nw; h = nh;
        }
        *pw = w; *ph = h;
    }
    void present(const Screen& s) override {
        buf.resize((size_t)s.w * s.h);
        for (size_t i = 0; i < buf.size(); i++) {
            buf[i].Char.UnicodeChar = (WCHAR)cp437ToUnicode(s.cells[i].ch);
            buf[i].Attributes = s.cells[i].attr;
        }
        COORD size{(SHORT)s.w, (SHORT)s.h}, origin{0, 0};
        SMALL_RECT r{0, 0, (SHORT)(s.w - 1), (SHORT)(s.h - 1)};
        WriteConsoleOutputW(hIde, buf.data(), size, origin, &r);
        CONSOLE_CURSOR_INFO ci{s.curBig ? 100u : 15u, s.curVisible ? TRUE : FALSE};
        SetConsoleCursorInfo(hIde, &ci);
        if (s.curVisible) { COORD c{(SHORT)s.curX, (SHORT)s.curY}; SetConsoleCursorPosition(hIde, c); }
    }
    static int vkToKey(WORD vk) {
        switch (vk) {
        case VK_UP: return K_UP; case VK_DOWN: return K_DOWN; case VK_LEFT: return K_LEFT; case VK_RIGHT: return K_RIGHT;
        case VK_HOME: return K_HOME; case VK_END: return K_END; case VK_PRIOR: return K_PGUP; case VK_NEXT: return K_PGDN;
        case VK_INSERT: return K_INS; case VK_DELETE: return K_DEL; case VK_RETURN: return K_ENTER; case VK_ESCAPE: return K_ESC;
        case VK_TAB: return K_TAB; case VK_BACK: return K_BS; case VK_CANCEL: case VK_PAUSE: return K_BREAK;
        }
        if (vk >= VK_F1 && vk <= VK_F12) return K_F1 + (vk - VK_F1);
        return 0;
    }
    Event poll(int timeoutMs) override {
        for (;;) {
            if (!queue.empty()) { Event e = queue.front(); queue.erase(queue.begin()); return e; }
            if (WaitForSingleObject(hIn, timeoutMs < 0 ? INFINITE : (DWORD)timeoutMs) != WAIT_OBJECT_0) { Event e; e.type = Event::IDLE; return e; }
            INPUT_RECORD ir[32];
            DWORD n = 0;
            if (!ReadConsoleInputW(hIn, ir, 32, &n) || n == 0) continue;
            for (DWORD i = 0; i < n; i++) translate(ir[i]);
            if (queue.empty() && timeoutMs >= 0) { Event e; e.type = Event::IDLE; return e; }
        }
    }
    void translate(const INPUT_RECORD& r) {
        if (r.EventType == WINDOW_BUFFER_SIZE_EVENT) { Event e; e.type = Event::RESIZE; queue.push_back(e); return; }
        if (r.EventType == KEY_EVENT) {
            const KEY_EVENT_RECORD& k = r.Event.KeyEvent;
            if (!k.bKeyDown) return;
            WORD vk = k.wVirtualKeyCode;
            if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL || vk == VK_LWIN || vk == VK_RWIN) return;
            DWORD st = k.dwControlKeyState;
            Event e;
            e.type = Event::KEY;
            bool altGr = (st & RIGHT_ALT_PRESSED) && (st & LEFT_CTRL_PRESSED);
            if (!altGr) {
                if (st & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) e.mods |= M_CTRL;
                if (st & (LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED)) e.mods |= M_ALT;
            }
            if (st & SHIFT_PRESSED) e.mods |= M_SHIFT;
            int key = vkToKey(vk);
            if (key) e.key = key;
            else if ((e.mods & (M_CTRL | M_ALT)) && ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))) { e.key = vk; e.mods &= ~M_SHIFT; }
            else if ((e.mods & (M_CTRL | M_ALT)) && vk == VK_OEM_MINUS) { e.key = '-'; }
            else if ((e.mods & (M_CTRL | M_ALT)) && vk == VK_OEM_PLUS) { e.key = '='; }
            else if (k.uChar.UnicodeChar) {
                e.key = unicodeToCp437(k.uChar.UnicodeChar);
                if (e.key >= 32) e.mods &= ~M_SHIFT;
                if (altGr) e.mods = 0;
            } else return;
            for (int i = 0; i < std::max<int>(1, k.wRepeatCount); i++) queue.push_back(e);
            return;
        }
        if (r.EventType == MOUSE_EVENT) {
            const MOUSE_EVENT_RECORD& m = r.Event.MouseEvent;
            Event e;
            e.type = Event::MOUSE;
            CONSOLE_SCREEN_BUFFER_INFO bi;
            int top = 0;
            if (GetConsoleScreenBufferInfo(hIde, &bi)) top = bi.srWindow.Top;
            e.mx = m.dwMousePosition.X;
            e.my = m.dwMousePosition.Y - top;
            bool left = (m.dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED) != 0;
            bool right = (m.dwButtonState & RIGHTMOST_BUTTON_PRESSED) != 0;
            if (m.dwEventFlags & MOUSE_WHEELED) {
                e.wheel = ((short)HIWORD(m.dwButtonState)) > 0 ? -3 : 3;
                queue.push_back(e);
                return;
            }
            e.buttonHeld = left || right;
            e.right = right;
            if (m.dwEventFlags & DOUBLE_CLICK) { e.down = true; e.dbl = true; }
            else if (m.dwEventFlags & MOUSE_MOVED) { e.move = true; }
            else if ((left && !lastLeft) || (right && !lastRight)) e.down = true;
            else if ((!left && lastLeft) || (!right && lastRight)) { e.up = true; e.right = lastRight && !right; }
            lastLeft = left; lastRight = right;
            queue.push_back(e);
        }
    }
    int runProgram(const std::string& cmdline, const std::string& dir, std::string* error) override {
        SetConsoleActiveScreenBuffer(hOrig);
        SetConsoleMode(hIn, origInMode);
        SetConsoleMode(hOrig, origOutMode);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        std::wstring cl = widen(cmdline), wd = widen(dir);
        int code = -1;
        if (CreateProcessW(nullptr, &cl[0], nullptr, nullptr, FALSE, 0, nullptr, dir.empty() ? nullptr : wd.c_str(), &si, &pi)) {
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD c = 0;
            GetExitCodeProcess(pi.hProcess, &c);
            code = (int)c;
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        } else if (error) *error = "Unable to execute " + cmdline;
        FlushConsoleInputBuffer(hIn);
        SetConsoleMode(hIn, ENABLE_EXTENDED_FLAGS | ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT);
        SetConsoleActiveScreenBuffer(hIde);
        return code;
    }
    void userMode(bool on) override {
        if (on) {
            SetConsoleActiveScreenBuffer(hOrig);
            SetConsoleMode(hIn, origInMode);
            SetConsoleMode(hOrig, origOutMode);
        } else {
            SetConsoleMode(hIn, ENABLE_EXTENDED_FLAGS | ENABLE_MOUSE_INPUT | ENABLE_WINDOW_INPUT);
            SetConsoleActiveScreenBuffer(hIde);
        }
    }
    void showUserScreen() override {
        SetConsoleActiveScreenBuffer(hOrig);
        FlushConsoleInputBuffer(hIn);
        for (;;) {
            INPUT_RECORD ir;
            DWORD n;
            // wait on the handle first: some consoles do not repaint during a blocking read
            if (WaitForSingleObject(hIn, 100) != WAIT_OBJECT_0) continue;
            if (!ReadConsoleInputW(hIn, &ir, 1, &n)) break;
            if (ir.EventType == KEY_EVENT && ir.Event.KeyEvent.bKeyDown) {
                WORD vk = ir.Event.KeyEvent.wVirtualKeyCode;
                if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU) break;
            }
            if (ir.EventType == MOUSE_EVENT && (ir.Event.MouseEvent.dwButtonState & 3) && !(ir.Event.MouseEvent.dwEventFlags & MOUSE_MOVED)) break;
        }
        SetConsoleActiveScreenBuffer(hIde);
    }
    bool setClipboard(const std::string& s) override {
        std::string u = cp437ToUtf8(s);
        std::string crlf;
        for (char c : u) { if (c == '\n') crlf += '\r'; crlf += c; }
        int n = MultiByteToWideChar(CP_UTF8, 0, crlf.c_str(), (int)crlf.size() + 1, nullptr, 0);
        if (!OpenClipboard(nullptr)) return false;
        EmptyClipboard();
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n * sizeof(WCHAR));
        if (g) {
            WCHAR* p = (WCHAR*)GlobalLock(g);
            MultiByteToWideChar(CP_UTF8, 0, crlf.c_str(), (int)crlf.size() + 1, p, n);
            GlobalUnlock(g);
            SetClipboardData(CF_UNICODETEXT, g);
        }
        CloseClipboard();
        return true;
    }
    bool getClipboard(std::string* s) override {
        if (!OpenClipboard(nullptr)) return false;
        HANDLE g = GetClipboardData(CF_UNICODETEXT);
        bool ok = false;
        if (g) {
            const WCHAR* p = (const WCHAR*)GlobalLock(g);
            if (p) {
                int n = WideCharToMultiByte(CP_UTF8, 0, p, -1, nullptr, 0, nullptr, nullptr);
                std::string u(n, 0);
                WideCharToMultiByte(CP_UTF8, 0, p, -1, &u[0], n, nullptr, nullptr);
                if (!u.empty() && u.back() == 0) u.pop_back();
                std::string t;
                for (char c : u) if (c != '\r') t += c;
                *s = utf8ToCp437(t);
                ok = true;
                GlobalUnlock(g);
            }
        }
        CloseClipboard();
        return ok;
    }
};
Terminal* createTerminal() { return new Win32Terminal(); }

#else
// ---------------------------------------------------------------- POSIX terminal (xterm compatible)
class PosixTerminal : public Terminal {
    termios orig{};
    Screen prev;
    bool first = true;
    std::string inbuf;
    std::vector<Event> queue;
    bool mouseDown = false;
    static const uint8_t* rgb(int c) {
        static const uint8_t pal[16][3] = {{0, 0, 0}, {0, 0, 170}, {0, 170, 0}, {0, 170, 170}, {170, 0, 0}, {170, 0, 170}, {170, 85, 0}, {170, 170, 170},
                                           {85, 85, 85}, {85, 85, 255}, {85, 255, 85}, {85, 255, 255}, {255, 85, 85}, {255, 85, 255}, {255, 255, 85}, {255, 255, 255}};
        return pal[c & 15];
    }
    void out(const std::string& s) { size_t o = 0; while (o < s.size()) { ssize_t n = write(1, s.data() + o, s.size() - o); if (n <= 0) break; o += n; } }
public:
    void init() override {
        tcgetattr(0, &orig);
        termios raw = orig;
        raw.c_iflag &= ~(IXON | ICRNL | BRKINT | INPCK | ISTRIP);
        raw.c_lflag &= ~(ECHO | ICANON | ISIG | IEXTEN);
        raw.c_oflag &= ~OPOST;
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(0, TCSAFLUSH, &raw);
        out("\x1b[?1049h\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[?25l");
        first = true;
    }
    void shutdown() override {
        out("\x1b[0m\x1b[?1006l\x1b[?1002l\x1b[?1000l\x1b[?25h\x1b[?1049l");
        tcsetattr(0, TCSAFLUSH, &orig);
    }
    void getSize(int* pw, int* ph) override {
        winsize ws{};
        if (ioctl(1, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) { *pw = ws.ws_col; *ph = ws.ws_row; }
        else { *pw = 80; *ph = 25; }
    }
    void present(const Screen& s) override {
        std::string o;
        bool full = first || prev.w != s.w || prev.h != s.h;
        int lastAttr = -1;
        int cx = -1, cy = -1;
        for (int y = 0; y < s.h; y++) {
            for (int x = 0; x < s.w; x++) {
                const Cell& c = *s.at(x, y);
                if (!full && *prev.at(x, y) == c) continue;
                if (cx != x || cy != y) { o += "\x1b[" + std::to_string(y + 1) + ";" + std::to_string(x + 1) + "H"; }
                if (c.attr != lastAttr) {
                    const uint8_t* f = rgb(c.attr & 15);
                    const uint8_t* b = rgb((c.attr >> 4) & 7);
                    char tmp[64];
                    snprintf(tmp, sizeof tmp, "\x1b[38;2;%d;%d;%d;48;2;%d;%d;%dm", f[0], f[1], f[2], b[0], b[1], b[2]);
                    o += tmp;
                    lastAttr = c.attr;
                }
                appendUtf8(o, cp437ToUnicode(c.ch));
                cx = x + 1; cy = y;
            }
        }
        if (s.curVisible) o += "\x1b[" + std::to_string(s.curY + 1) + ";" + std::to_string(s.curX + 1) + "H\x1b[?25h" + (s.curBig ? "\x1b[2 q" : "\x1b[4 q");
        else o += "\x1b[?25l";
        out(o);
        prev = s;
        first = false;
    }
    bool readMore(int timeoutMs) {
        fd_set fs;
        FD_ZERO(&fs);
        FD_SET(0, &fs);
        timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        if (select(1, &fs, nullptr, nullptr, timeoutMs < 0 ? nullptr : &tv) <= 0) return false;
        char b[256];
        ssize_t n = read(0, b, sizeof b);
        if (n <= 0) return false;
        inbuf.append(b, n);
        return true;
    }
    static int modsFromParam(int p) { p -= 1; int m = 0; if (p & 1) m |= M_SHIFT; if (p & 2) m |= M_ALT; if (p & 4) m |= M_CTRL; return m; }
    void parse() {
        while (!inbuf.empty()) {
            unsigned char c = inbuf[0];
            Event e;
            e.type = Event::KEY;
            if (c == 0x1b) {
                if (inbuf.size() == 1) {
                    // lone ESC: wait briefly for the rest of a sequence
                    if (readMore(30)) continue;
                    e.key = K_ESC; inbuf.erase(0, 1); queue.push_back(e); continue;
                }
                if (inbuf[1] == '[' || inbuf[1] == 'O') {
                    size_t i = 2;
                    if (inbuf[1] == '[' && i < inbuf.size() && inbuf[i] == '<') {
                        // SGR mouse: ESC [ < b ; x ; y M/m
                        size_t end = inbuf.find_first_of("Mm", i);
                        if (end == std::string::npos) { if (!readMore(30)) inbuf.clear(); continue; }
                        int b = 0, x = 0, y = 0;
                        sscanf(inbuf.c_str() + 3, "%d;%d;%d", &b, &x, &y);
                        bool release = inbuf[end] == 'm';
                        inbuf.erase(0, end + 1);
                        Event m;
                        m.type = Event::MOUSE;
                        m.mx = x - 1; m.my = y - 1;
                        if (b & 64) { m.wheel = (b & 1) ? 3 : -3; queue.push_back(m); continue; }
                        m.right = (b & 3) == 2;
                        if (b & 32) { m.move = true; m.buttonHeld = true; }
                        else if (release) { m.up = true; mouseDown = false; }
                        else { m.down = true; m.buttonHeld = true; mouseDown = true; }
                        queue.push_back(m);
                        continue;
                    }
                    while (i < inbuf.size() && ((inbuf[i] >= '0' && inbuf[i] <= '9') || inbuf[i] == ';')) i++;
                    if (i >= inbuf.size()) { if (!readMore(30)) inbuf.clear(); continue; }
                    std::string params = inbuf.substr(2, i - 2);
                    char fin = inbuf[i];
                    inbuf.erase(0, i + 1);
                    int p1 = 0, p2 = 1;
                    sscanf(params.c_str(), "%d;%d", &p1, &p2);
                    e.mods = modsFromParam(p2);
                    switch (fin) {
                    case 'A': e.key = K_UP; break; case 'B': e.key = K_DOWN; break; case 'C': e.key = K_RIGHT; break; case 'D': e.key = K_LEFT; break;
                    case 'H': e.key = K_HOME; break; case 'F': e.key = K_END; break;
                    case 'P': e.key = K_F1; break; case 'Q': e.key = K_F2; break; case 'R': e.key = K_F3; break; case 'S': e.key = K_F4; break;
                    case 'Z': e.key = K_TAB; e.mods = M_SHIFT; break;
                    case '~':
                        switch (p1) {
                        case 1: case 7: e.key = K_HOME; break; case 4: case 8: e.key = K_END; break;
                        case 2: e.key = K_INS; break; case 3: e.key = K_DEL; break; case 5: e.key = K_PGUP; break; case 6: e.key = K_PGDN; break;
                        case 11: e.key = K_F1; break; case 12: e.key = K_F2; break; case 13: e.key = K_F3; break; case 14: e.key = K_F4; break;
                        case 15: e.key = K_F5; break; case 17: e.key = K_F6; break; case 18: e.key = K_F7; break; case 19: e.key = K_F8; break;
                        case 20: e.key = K_F9; break; case 21: e.key = K_F10; break; case 23: e.key = K_F11; break; case 24: e.key = K_F12; break;
                        default: continue;
                        }
                        break;
                    default: continue;
                    }
                    queue.push_back(e);
                    continue;
                }
                // Alt+key
                unsigned char k = inbuf[1];
                inbuf.erase(0, 2);
                e.mods = M_ALT;
                if (k >= 1 && k <= 26) { e.key = 'A' + k - 1; e.mods |= M_CTRL; }
                else if (k == 127 || k == 8) e.key = K_BS;
                else e.key = toupper(k);
                queue.push_back(e);
                continue;
            }
            inbuf.erase(0, 1);
            if (c == 13 || c == 10) e.key = K_ENTER;
            else if (c == 9) e.key = K_TAB;
            else if (c == 127 || c == 8) e.key = K_BS;
            else if (c >= 1 && c <= 26) { e.key = 'A' + c - 1; e.mods = M_CTRL; }
            else if (c == 0x1C) e.key = K_BREAK;      // Ctrl+\ stands in for Ctrl+Break
            else if (c >= 0x80) {
                // UTF-8 sequence
                std::string seq(1, (char)c);
                int need = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : 3;
                while ((int)seq.size() <= need) { if (inbuf.empty() && !readMore(30)) break; seq += inbuf[0]; inbuf.erase(0, 1); }
                std::string cp = utf8ToCp437(seq);
                e.key = cp.empty() ? '?' : (unsigned char)cp[0];
            } else e.key = c;
            queue.push_back(e);
        }
    }
    Event poll(int timeoutMs) override {
        for (;;) {
            if (!queue.empty()) { Event e = queue.front(); queue.erase(queue.begin()); return e; }
            int pw, ph;
            getSize(&pw, &ph);
            if (!first && (pw != prev.w || ph != prev.h)) { Event e; e.type = Event::RESIZE; return e; }
            if (!readMore(timeoutMs < 0 ? 200 : timeoutMs)) { if (timeoutMs >= 0) { Event e; e.type = Event::IDLE; return e; } continue; }
            parse();
        }
    }
    int runProgram(const std::string& cmdline, const std::string& dir, std::string* error) override {
        shutdown();
        std::string cmd = (dir.empty() ? "" : "cd '" + dir + "' && ") + cmdline;
        int st = system(cmd.c_str());
        if (st == -1 && error) *error = "Unable to execute " + cmdline;
        init();
        return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    }
    void showUserScreen() override {
        out("\x1b[?1049l");
        for (;;) { if (readMore(200)) { inbuf.clear(); break; } }
        out("\x1b[?1049h");
        first = true;
    }
};
Terminal* createTerminal() { return new PosixTerminal(); }
#endif

} // namespace tui
