// app.cpp - RetroC IDE application core: events, menus, windows, files
#include "ide.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <sys/stat.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#include <limits.h>
#endif

namespace fs = std::filesystem;

namespace ide {

App* g_app = nullptr;

const PersonalityInfo kPersonalities[9] = {
    {"tc1", "Turbo C 1.0"}, {"tc15", "Turbo C 1.5"}, {"tc2", "Turbo C 2.0"}, {"tcpp1", "Turbo C++ 1.0"}, {"tcpp3", "Turbo C++ 3.0"},
    {"bc2", "Borland C++ 2.0"}, {"bc3", "Borland C++ 3.1"}, {"bc4", "Borland C++ 4.5"}, {"bc5", "Borland C++ 5.02"}};
const char* const kModelNames[6] = {"Tiny", "Small", "Medium", "Compact", "Large", "Huge"};

// ---------------------------------------------------------------- file helpers
#ifdef _WIN32
const char kSep = '\\';
#else
const char kSep = '/';
#endif

std::string toUpperStr(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }
std::string toLowerStr(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string absPath(const std::string& p) {
    if (p.empty()) return p;
    std::error_code ec;
    fs::path a = fs::absolute(fs::u8path(p), ec);
    if (ec) return p;
    std::string s = a.lexically_normal().u8string();
    while (s.size() > 1 && (s.back() == '/' || s.back() == '\\') && !(s.size() == 3 && s[1] == ':')) s.pop_back();
    return s;
}
std::string dirOf(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    if (s == std::string::npos) return ".";
    if (s == 0) return p.substr(0, 1);
    if (s == 2 && p[1] == ':') return p.substr(0, 3);
    return p.substr(0, s);
}
std::string fileName(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}
std::string extOf(const std::string& p) {
    std::string f = fileName(p);
    size_t d = f.rfind('.');
    return d == std::string::npos ? "" : toLowerStr(f.substr(d));
}
std::string joinPath(const std::string& d, const std::string& f) {
    if (d.empty() || d == ".") return f;
    if (d.back() == '/' || d.back() == '\\') return d + f;
    return d + kSep + f;
}
bool exists(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0; }
bool isDir(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 && (st.st_mode & S_IFDIR); }
long long fileTime(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 ? (long long)st.st_mtime : -1; }
long long fileSize(const std::string& p) { struct stat st; return stat(p.c_str(), &st) == 0 ? (long long)st.st_size : -1; }
std::string currentDir() {
    std::error_code ec;
    std::string s = fs::current_path(ec).u8string();
    return s;
}
bool setCurrentDir(const std::string& d) {
    std::error_code ec;
    fs::current_path(fs::u8path(d), ec);
    return !ec;
}
std::string exePath() {
#ifdef _WIN32
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, buf, sizeof buf);
    return std::string(buf, n);
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    return n > 0 ? std::string(buf, n) : std::string();
#endif
}
static bool wildOne(const char* m, const char* n) {
    if (!*m) return !*n;
    if (*m == '*') {
        for (const char* k = n;; k++) { if (wildOne(m + 1, k)) return true; if (!*k) return false; }
    }
    if (!*n) return false;
    if (*m == '?' || tolower((unsigned char)*m) == tolower((unsigned char)*n)) return wildOne(m + 1, n + 1);
    return false;
}
bool wildMatch(const std::string& mask, const std::string& name) {
    size_t s = 0;
    while (s <= mask.size()) {
        size_t e = mask.find(';', s);
        if (e == std::string::npos) e = mask.size();
        std::string one = trim(mask.substr(s, e - s));
        if (!one.empty()) {
            if (one == "*.*" || wildOne(one.c_str(), name.c_str())) return true;
        }
        s = e + 1;
    }
    return false;
}
std::string quoteArg(const std::string& s) {
    if (!s.empty() && s.find_first_of(" \t\"&()") == std::string::npos) return s;
    return "\"" + s + "\"";
}

// ---------------------------------------------------------------- startup
static void usageExit() {
    printf("RetroC IDE 0.4\n\nSyntax: rcide [options] [file...]\n"
           "  file.prj        open a project\n"
           "  --script FILE   run the IDE from a test script (no terminal)\n"
           "  --size WxH      screen size for --script (default 80x25)\n");
    exit(0);
}

void App::init(int argc, char** argv) {
    g_app = this;
    std::string script;
    int sw = 80, sh = 25;
    std::vector<std::string> files;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--script" && i + 1 < argc) script = argv[++i];
        else if (a == "--size" && i + 1 < argc) sscanf(argv[++i], "%dx%d", &sw, &sh);
        else if (a == "-h" || a == "--help" || a == "/?") usageExit();
        else files.push_back(a);
    }
    // locate the compiler and its home (include/, lib/)
    std::string exe = exePath();
    std::string d = dirOf(exe);
    if (const char* e = getenv("RCC_HOME")) home = e;
    else {
        for (std::string cand : {d, d + "/..", d + "/../.."}) if (exists(cand + "/include/stdio.h")) { home = absPath(cand); break; }
        if (home.empty()) home = absPath(d + "/..");
    }
#ifdef _WIN32
    const char* rccName = "rcc.exe";
#else
    const char* rccName = "rcc";
#endif
    for (std::string cand : {joinPath(d, rccName), joinPath(home, std::string("bin") + kSep + rccName), joinPath(home, std::string("build") + kSep + rccName),
                             joinPath(home, rccName)})
        if (exists(cand)) { rccPath = cand; break; }
    if (rccPath.empty()) rccPath = rccName;
#ifndef _WIN32
    set.winRunner = "wine \"%p\" %a";
#endif
    set.dosRunner = "dosbox \"%p\"";

    if (!script.empty()) { g_term = createScriptTerminal(script, sw, sh); scripted = true; }
    else g_term = createTerminal();
    g_term->init();
    int w, h;
    g_term->getSize(&w, &h);
    g_scr.resize(std::max(w, 40), std::max(h, 12));

    loadConfig();
    g_drawBase = [this](Screen& s) { drawBase(s); };
    g_onResize = [this]() {
        Rect dsk = desktop();
        for (auto& w2 : wins) {
            if (w2->zoomed) { w2->r = dsk; continue; }
            if (w2->r.right() > dsk.right()) w2->r.x = std::max(0, dsk.right() - w2->r.w);
            if (w2->r.bottom() > dsk.bottom()) w2->r.y = std::max(dsk.y, dsk.bottom() - w2->r.h);
            w2->r.w = std::min(w2->r.w, dsk.w);
            w2->r.h = std::min(w2->r.h, dsk.h);
        }
    };
    buildMenu();

    bool opened = false;
    for (auto& f : files) {
        if (extOf(f) == ".prj") { openProject(absPath(f)); opened = true; }
        else { openFile(f); opened = true; }
    }
    if (!opened && set.autoSaveDesktop && !scripted) opened = loadDesktop();
    if (!opened) newEditor();
}

Rect App::desktop() const { return Rect(0, 1, g_scr.w, g_scr.h - 2); }

// ---------------------------------------------------------------- menus
void App::buildMenu() {
    using M = MenuItem;
    std::vector<MenuItem> fileMenu = {
        M::item("~N~ew", cmNew, "", "Create a new file in a new Edit window"),
        M::item("~O~pen...", cmOpen, "F3", "Locate and open a file in an Edit window"),
        M::item("~S~ave", cmSave, "F2", "Save the file in the active Edit window"),
        M::item("Save ~a~s...", cmSaveAs, "", "Save the current file under a different name"),
        M::item("Save a~l~l", cmSaveAll, "", "Save all modified files"),
        M::separator(),
        M::item("~C~hange dir...", cmChDir, "", "Choose a new default directory"),
        M::item("~P~rint", cmPrint, "", "Print the contents of the active Edit window"),
        M::item("~D~OS shell", cmShell, "", "Temporarily exit to the operating system shell"),
        M::item("E~x~it", cmExit, "Alt+X", "Exit the IDE"),
    };
    if (!set.recent.empty()) {
        fileMenu.push_back(M::separator());
        for (size_t i = 0; i < set.recent.size() && i < 9; i++) {
            std::string p = set.recent[i];
            if (p.size() > 34) p = "..." + p.substr(p.size() - 31);
            fileMenu.push_back(M::item("~" + std::to_string(i + 1) + "~ " + p, cmRecent0 + (int)i, "", "Open " + set.recent[i]));
        }
    }
    menu.items = {
        M::submenu("~\xF0~", {
            M::item("~A~bout...", cmAbout, "", "Show version and copyright information"),
            M::separator(),
            M::item("~C~lear desktop", cmClearDesktop, "", "Close all windows on the desktop, clear history lists"),
            M::item("~R~epaint desktop", cmRepaint, "", "Redraw the screen"),
        }, "System commands"),
        M::submenu("~F~ile", fileMenu, "File management commands (Open, New, Save, etc.)"),
        M::submenu("~E~dit", {
            M::item("~U~ndo", cmUndo, "Alt+BkSp", "Undo the previous editor operation"),
            M::item("~R~edo", cmRedo, "Shift+Alt+BkSp", "Redo the previously undone editor operation"),
            M::separator(),
            M::item("Cu~t~", cmCut, "Shift+Del", "Remove the selected text and put it in the Clipboard"),
            M::item("~C~opy", cmCopy, "Ctrl+Ins", "Copy the selected text into the Clipboard"),
            M::item("~P~aste", cmPaste, "Shift+Ins", "Insert selected text from the Clipboard at the cursor position"),
            M::item("C~l~ear", cmClear, "Ctrl+Del", "Delete the selected text"),
            M::item("Select ~a~ll", cmSelectAll, "", "Select the whole file"),
            M::separator(),
            M::item("Copy e~x~ample", cmCopyExample, "", "Copy the example in the current Help window to the Clipboard"),
            M::item("~S~how clipboard", cmShowClip, "", "Open the Clipboard window"),
        }, "Cut-and-paste editing commands"),
        M::submenu("~S~earch", {
            M::item("~F~ind...", cmFind, "", "Search for text"),
            M::item("~R~eplace...", cmReplace, "", "Search for text and replace it with new text"),
            M::item("~S~earch again", cmSearchAgain, "Ctrl+L", "Repeat the last Find or Replace operation"),
            M::separator(),
            M::item("~G~o to line number...", cmGotoLine, "", "Move the cursor to a specified line number"),
            M::item("~P~revious error", cmPrevMsg, "Alt+F7", "Move the cursor to the position of the previous message"),
            M::item("~N~ext error", cmNextMsg, "Alt+F8", "Move the cursor to the position of the next message"),
            M::item("~L~ocate function...", cmLocateFunc, "", "Search for a function definition"),
            M::item("~M~atching brace", cmMatchPair, "Ctrl+Q [", "Find the brace, bracket or parenthesis matching the one at the cursor"),
        }, "Text and error search commands"),
        M::submenu("~R~un", {
            M::item("~R~un", cmRun, "Ctrl+F9", "Make and run the current program"),
            M::item("~P~rogram reset", cmReset, "Ctrl+F2", "Halt debugging session"),
            M::item("~G~o to cursor", cmGotoCursor, "F4", "Run program from run bar to cursor position"),
            M::item("~T~race into", cmTrace, "F7", "Execute one line, tracing into functions"),
            M::item("~S~tep over", cmStep, "F8", "Execute one line, skipping over function calls"),
            M::item("~A~rguments...", cmArgs, "", "Set command line arguments to be passed to the program"),
        }, "Execute or single-step through a program"),
        M::submenu("~C~ompile", {
            M::item("~C~ompile", cmCompile, "Alt+F9", "Compile the file in the active Edit window (check for errors)"),
            M::item("~M~ake", cmMake, "F9", "Rebuild the program if any source is newer than the executable"),
            M::item("~L~ink", cmLink, "", "Link the program (compiles all sources)"),
            M::item("~B~uild all", cmBuild, "", "Rebuild the whole program regardless of date"),
            M::separator(),
            M::item("~I~nformation...", cmInfo, "", "Show the last compile results and the current settings"),
            M::item("~R~emove messages", cmRemoveMsgs, "", "Remove all messages from the Message window"),
        }, "Compile, make or build the program"),
        M::submenu("~D~ebug", {
            M::item("~I~nspect...", cmInspect, "Alt+F4", "Inspect a data element"),
            M::item("~E~valuate/modify...", cmEvaluate, "Ctrl+F4", "Evaluate a variable or expression"),
            M::item("~C~all stack...", cmCallStack, "Ctrl+F3", "Show the function calls that got the program to this point"),
            M::item("~W~atches", cmAddWatch, "Ctrl+F7", "Add a watch expression"),
            M::item("Toggle ~b~reakpoint", cmBreakpoint, "Ctrl+F8", "Set or clear a breakpoint at the cursor"),
            M::item("Brea~k~points...", cmBreakpoints, "", "View and edit breakpoints"),
        }, "Inspect and change data, set breakpoints and watches"),
        M::submenu("~P~roject", {
            M::item("~O~pen project...", cmOpenPrj, "", "Load or create a project file"),
            M::item("~C~lose project", cmClosePrj, "", "Close the current project"),
            M::separator(),
            M::item("~A~dd item...", cmAddItem, "", "Add a file to the project"),
            M::item("~D~elete item", cmDelItem, "", "Delete the selected file from the project"),
        }, "Manage a multi-file project"),
        M::submenu("~O~ptions", {
            M::item("~C~ompiler...", cmOptCompiler, "", "Target, memory model, compiler personality and defines"),
            M::item("~L~inker...", cmOptLinker, "", "Link map and Windows subsystem"),
            M::item("~D~irectories...", cmOptDirs, "", "Include and output directories"),
            M::submenu("~E~nvironment", {
                M::item("~P~references...", cmOptPrefs, "", "Auto save options"),
                M::item("~E~ditor...", cmOptEditor, "", "Editor options: tabs, indentation, highlighting"),
            }, "Customize the IDE"),
            M::item("~D~ebugger...", cmOptDebugger, "", "Source debugging (debug information in the program)"),
            M::item("~R~un...", cmOptRun, "", "How DOS and Windows programs are started"),
            M::separator(),
            M::item("~S~ave", cmOptSave, "", "Save the options to the configuration file"),
        }, "Set compiler, editor and environment options"),
        M::submenu("~W~indow", {
            M::item("~S~ize/Move", cmSizeMove, "Ctrl+F5", "Change the size or position of the active window"),
            M::item("~Z~oom", cmZoom, "F5", "Enlarge or restore the size of the active window"),
            M::item("~T~ile", cmTile, "", "Arrange windows on the desktop by tiling"),
            M::item("C~a~scade", cmCascade, "", "Arrange windows on the desktop by cascading"),
            M::item("~N~ext", cmNextWin, "F6", "Make the next window active"),
            M::item("~P~revious", cmPrevWin, "Shift+F6", "Make the previous window active"),
            M::item("~C~lose", cmCloseWin, "Alt+F3", "Close the active window"),
            M::item("Close a~l~l", cmCloseAll, "", "Close all windows"),
            M::separator(),
            M::item("~M~essage", cmMessageWin, "", "Open the Message window"),
            M::item("~P~roject", cmProjectWin, "", "Open the Project window"),
            M::item("~W~atch", cmWatchWin, "", "Open the Watch window"),
            M::item("~R~egister", cmRegisterWin, "", "Open the Register window"),
            M::item("~U~ser screen", cmUserScreen, "Alt+F5", "Switch to the full-screen user output"),
            M::separator(),
            M::item("~L~ist all...", cmListWin, "Alt+0", "Show a list of all open windows"),
        }, "Open, arrange and list windows"),
        M::submenu("~H~elp", {
            M::item("~C~ontents", cmHelpContents, "", "Show table of contents for online Help"),
            M::item("~I~ndex", cmHelpIndex, "Shift+F1", "Show index for online Help"),
            M::item("~T~opic search", cmTopicSearch, "Ctrl+F1", "Display help on the word at the cursor"),
            M::item("~P~revious topic", cmPrevTopic, "Alt+F1", "Redisplay the last-viewed online Help screen"),
            M::item("~H~elp on help", cmHelpOnHelp, "", "How to use online Help"),
            M::item("~K~eyboard", cmHelpKeyboard, "", "Editor and IDE keyboard reference"),
            M::separator(),
            M::item("~A~bout...", cmAbout, "", "Show version and copyright information"),
        }, "Get online help"),
    };
    menu.enabled = [this](int c) { return enabled(c); };
}

// ---------------------------------------------------------------- drawing
struct StatusItem { int x0, x1; int key, mods; };
static std::vector<StatusItem> g_statusItems;

void App::drawStatus(Screen& s) {
    int y = s.h - 1;
    s.fill(Rect(0, y, s.w, 1), ' ', col::Status);
    g_statusItems.clear();
    if (!g_statusHint.empty()) {
        int x = s.hotText(1, y, "~F1~ Help", col::Status, col::StatusHot);
        g_statusItems.push_back({1, 1 + x, K_F1, 0});
        s.put(2 + x, y, box::SV, col::Status);
        s.text(4 + x, y, g_statusHint, col::Status, s.w - 5 - x);
        return;
    }
    struct It { const char* t; int key, mods; };
    std::vector<It> items;
    Window* a = active();
    WinKind k = a ? a->kind() : WK_EDIT;
    if (!a) items = {{"~F1~ Help", K_F1, 0}, {"~F3~ Open", K_F3, 0}, {"~Alt+X~ Exit", 'X', M_ALT}, {"~F10~ Menu", K_F10, 0}};
    else if (k == WK_EDIT) items = {{"~F1~ Help", K_F1, 0}, {"~F2~ Save", K_F2, 0}, {"~F3~ Open", K_F3, 0}, {"~Alt+F9~ Compile", K_F9, M_ALT},
                                    {"~F9~ Make", K_F9, 0}, {"~F10~ Menu", K_F10, 0}};
    else if (k == WK_MESSAGE) items = {{"~F1~ Help", K_F1, 0}, {"~\x11\xD9~ Edit source", K_ENTER, 0}, {"~Space~ View source", ' ', 0},
                                       {"~F10~ Menu", K_F10, 0}};
    else if (k == WK_HELP) items = {{"~F1~ Help on help", K_F1, 0}, {"~Alt+F1~ Previous topic", K_F1, M_ALT}, {"~Shift+F1~ Help index", K_F1, M_SHIFT},
                                    {"~Esc~ Close help", K_ESC, 0}};
    else items = {{"~F1~ Help", K_F1, 0}, {"~Ins~ Add", K_INS, 0}, {"~Del~ Delete", K_DEL, 0}, {"~\x11\xD9~ Open", K_ENTER, 0}, {"~F10~ Menu", K_F10, 0}};
    int x = 1;
    for (auto& it : items) {
        int n = s.hotText(x, y, it.t, col::Status, col::StatusHot);
        g_statusItems.push_back({x, x + n, it.key, it.mods});
        x += n + 2;
    }
    if (a && a->kind() == WK_EDIT && !g_edOpts.insertMode && x + 10 < s.w) s.text(s.w - 11, y, "Overwrite", col::Status);
}

void App::drawBase(Screen& s) {
    s.fill(Rect(0, 1, s.w, s.h - 2), box::SHADE2, col::Desktop);
    for (size_t i = 0; i < wins.size(); i++) wins[i]->draw(s, i + 1 == wins.size());
    menu.draw(s);
    drawStatus(s);
}

// ---------------------------------------------------------------- windows
EditWindow* App::activeEditor() {
    Window* w = active();
    return w && w->kind() == WK_EDIT ? static_cast<EditWindow*>(w) : nullptr;
}
EditWindow* App::topEditor() {
    for (int i = (int)wins.size() - 1; i >= 0; i--)
        if (wins[i]->kind() == WK_EDIT && !static_cast<EditWindow*>(wins[i].get())->isClipboard) return static_cast<EditWindow*>(wins[i].get());
    return nullptr;
}

void App::activate(Window* w) {
    for (size_t i = 0; i < wins.size(); i++)
        if (wins[i].get() == w) {
            std::unique_ptr<Window> p = std::move(wins[i]);
            wins.erase(wins.begin() + i);
            wins.push_back(std::move(p));
            return;
        }
}

int App::freeNumber() {
    for (int n = 1; n <= 9; n++) {
        bool used = false;
        for (auto& w : wins) if (w->number == n) used = true;
        if (!used) return n;
    }
    return 0;
}

void App::addWindow(Window* w, bool act) {
    w->number = freeNumber();
    if (act) wins.emplace_back(w);
    else wins.insert(wins.end() - (wins.empty() ? 0 : 1), std::unique_ptr<Window>(w));
}

bool App::closeWindow(Window* w) {
    if (!w) return false;
    if (w->kind() == WK_EDIT) {
        EditWindow* e = static_cast<EditWindow*>(w);
        if (!confirmClose(e)) return false;
        if (!e->path.empty() && !e->ed.bpLines.empty()) closedBreakpoints[e->path] = e->ed.bpLines;
    }
    for (size_t i = 0; i < wins.size(); i++)
        if (wins[i].get() == w) { wins.erase(wins.begin() + i); break; }
    return true;
}

void App::zoom(Window* w) {
    if (!w) return;
    if (w->zoomed) { w->r = w->saved; w->zoomed = false; }
    else { w->saved = w->r; w->r = desktop(); w->zoomed = true; }
}

void App::tile() {
    Rect d = desktop();
    int n = (int)wins.size();
    if (!n) return;
    int cols = std::max(1, (int)std::sqrt((double)n));
    int rows = n / cols;
    int extra = n % cols;   // the last `extra` columns get one more row
    int idx = 0;
    for (int c = 0; c < cols; c++) {
        int rr = rows + (c >= cols - extra ? 1 : 0);
        int x0 = d.x + d.w * c / cols, x1 = d.x + d.w * (c + 1) / cols;
        for (int r = 0; r < rr && idx < n; r++, idx++) {
            int y0 = d.y + d.h * r / rr, y1 = d.y + d.h * (r + 1) / rr;
            Window* w = wins[idx].get();
            w->zoomed = false;
            w->r = Rect(x0, y0, x1 - x0, y1 - y0);
        }
    }
}

void App::cascade() {
    Rect d = desktop();
    int n = (int)wins.size();
    for (int i = 0; i < n; i++) {
        Window* w = wins[i].get();
        w->zoomed = false;
        int off = std::min(i, std::max(0, std::min(d.w - 20, d.h - 6)));
        w->r = Rect(d.x + off, d.y + off, d.w - off, d.h - off);
    }
}

void App::sizeMove(Window* w) {
    if (!w) return;
    std::string saved = g_statusHint;
    g_statusHint = "Move: \x18\x19\x1B\x1A   Size: Shift+\x18\x19\x1B\x1A   Done: \x11\xD9";
    Rect d = desktop();
    for (;;) {
        Event e = getEvent();
        if (e.type != Event::KEY) { if (e.type == Event::MOUSE && e.down) break; continue; }
        bool sh = e.mods & M_SHIFT;
        if (e.key == K_ENTER || e.key == K_ESC) break;
        if (sh) {
            if (e.key == K_LEFT && w->r.w > 16) w->r.w--;
            if (e.key == K_RIGHT && w->r.right() < d.right()) w->r.w++;
            if (e.key == K_UP && w->r.h > 4) w->r.h--;
            if (e.key == K_DOWN && w->r.bottom() < d.bottom()) w->r.h++;
        } else {
            if (e.key == K_LEFT && w->r.x > 0) w->r.x--;
            if (e.key == K_RIGHT && w->r.right() < d.right()) w->r.x++;
            if (e.key == K_UP && w->r.y > d.y) w->r.y--;
            if (e.key == K_DOWN && w->r.bottom() < d.bottom()) w->r.y++;
        }
        w->zoomed = false;
    }
    g_statusHint = saved;
}

void App::windowList() {
    Dialog d(52, 16, "Window List");
    ListBox* lb = d.add(new ListBox(Rect(3, 3, 34, 11)));
    d.add(new Label(2, 2, "~W~indows", lb));
    std::vector<Window*> order;
    for (int i = (int)wins.size() - 1; i >= 0; i--) {
        Window* w = wins[i].get();
        order.push_back(w);
        std::string t = w->title();
        lb->items.push_back(std::string(w->number ? std::to_string(w->number) : " ") + "  " + t);
    }
    lb->onActivate = [&] { d.press(cmOK); };
    d.add(new Button(39, 3, 11, "O~K~", cmOK, true));
    d.add(new Button(39, 6, 11, "~D~elete", cmUser + 1));
    d.add(new Button(39, 9, 11, "Cancel", cmCancel));
    d.onCommand = [&](Dialog&, int c) {
        if (c == cmUser + 1 && lb->sel < (int)order.size()) {
            if (closeWindow(order[lb->sel])) {
                order.erase(order.begin() + lb->sel);
                lb->items.erase(lb->items.begin() + lb->sel);
                lb->select(lb->sel);
            }
            return true;
        }
        return false;
    };
    if (d.run() == cmOK && lb->sel < (int)order.size()) activate(order[lb->sel]);
}

MessageWindow* App::messageWindow(bool create) {
    for (auto& w : wins) if (w->kind() == WK_MESSAGE) return static_cast<MessageWindow*>(w.get());
    if (!create) return nullptr;
    MessageWindow* m = new MessageWindow();
    Rect d = desktop();
    int h = std::max(5, std::min(9, d.h / 3));
    m->r = Rect(d.x, d.bottom() - h, d.w, h);
    addWindow(m, false);
    return m;
}

HelpWindow* App::helpWindow(bool create) {
    for (auto& w : wins) if (w->kind() == WK_HELP) return static_cast<HelpWindow*>(w.get());
    if (!create) return nullptr;
    HelpWindow* h = new HelpWindow();
    Rect d = desktop();
    int hw = std::min(d.w - 4, 72), hh = std::min(d.h - 2, 19);
    h->r = Rect(d.x + (d.w - hw) / 2, d.y + std::max(0, (d.h - hh) / 2), hw, hh);
    addWindow(h, true);
    return h;
}

ProjectWindow* App::projectWindow(bool create) {
    for (auto& w : wins) if (w->kind() == WK_PROJECT) return static_cast<ProjectWindow*>(w.get());
    if (!create) return nullptr;
    ProjectWindow* p = new ProjectWindow();
    Rect d = desktop();
    int h = std::max(5, std::min(9, d.h / 3));
    p->r = Rect(d.x, d.bottom() - h, d.w, h);
    addWindow(p, true);
    return p;
}

Window* App::windowAt(int x, int y) {
    for (int i = (int)wins.size() - 1; i >= 0; i--) if (wins[i]->r.contains(x, y)) return wins[i].get();
    return nullptr;
}

// ---------------------------------------------------------------- mouse
static struct DragState {
    enum Mode { NONE, MOVE, RESIZE, VTHUMB, HTHUMB, CONTENT } mode = NONE;
    Window* w = nullptr;
    int dx = 0, dy = 0;
} g_drag;

void App::mouseOnWindow(Window* w, const Event& e) {
    Rect r = w->r;
    int x = e.mx, y = e.my;
    if (e.wheel) {
        Rect in = w->inner();
        w->mouseContent(e, x - in.x, y - in.y, false);
        return;
    }
    if (!e.down) return;
    if (e.right) {
        if (w->kind() == WK_EDIT) {
            std::vector<MenuItem> local = {
                MenuItem::item("Cu~t~", cmCut, "Shift+Del"), MenuItem::item("~C~opy", cmCopy, "Ctrl+Ins"),
                MenuItem::item("~P~aste", cmPaste, "Shift+Ins"), MenuItem::separator(),
                MenuItem::item("~T~opic search", cmTopicSearch, "Ctrl+F1"), MenuItem::item("~F~ind...", cmFind),
                MenuItem::separator(), MenuItem::item("~O~pen file at cursor", cmOpenAtCursor), MenuItem::item("~S~ave", cmSave, "F2")};
            int c = popupMenu(x, y, local, [this](int c2) { return enabled(c2); });
            if (c) execute(c);
        }
        return;
    }
    if (y == r.y) {
        if (x >= r.x + 2 && x <= r.x + 4) { closeWindow(w); return; }
        if (x >= r.right() - 5 && x <= r.right() - 3) { zoom(w); return; }
        if (e.dbl) { zoom(w); return; }
        g_drag = {DragState::MOVE, w, x - r.x, y - r.y};
        return;
    }
    if (y == r.bottom() - 1 && x >= r.right() - 2) { g_drag = {DragState::RESIZE, w, 0, 0}; return; }
    int total, pos, page;
    if (x == r.right() - 1 && y > r.y && y < r.bottom() - 1 && w->vscroll(&total, &pos, &page)) {
        int click = y - r.y - 1;
        w->setVScroll(scrollHit(click, r.h - 2, total, pos, page));
        if (click > 0 && click < r.h - 3) g_drag = {DragState::VTHUMB, w, 0, 0};
        return;
    }
    if (y == r.bottom() - 1) {
        int hx = r.x + 18;
        std::string info = w->bottomInfo();
        hx = std::max(hx, r.x + 3 + (int)info.size());
        int hw = r.right() - 2 - hx;
        if (x >= hx && x < hx + hw && hw > 4 && w->hscroll(&total, &pos, &page)) {
            w->setHScroll(scrollHit(x - hx, hw, total, pos, page));
            g_drag = {DragState::HTHUMB, w, hx, hw};
        }
        return;
    }
    if (x == r.x || x == r.right() - 1) return;
    Rect in = w->inner();
    w->mouseContent(e, x - in.x, y - in.y, false);
    g_drag = {DragState::CONTENT, w, 0, 0};
}

// ---------------------------------------------------------------- events
void App::run() {
    while (!quit) {
        Event e = getEvent(scripted ? -1 : 1000);
        handleEvent(e);
    }
    if (set.autoSaveDesktop && !scripted) saveDesktop();
    if (set.autoSaveConfig && !scripted) saveConfig();
    if (prj.open()) saveProject();
    g_term->shutdown();
}

void App::handleEvent(const Event& e) {
    if (e.type == Event::MOUSE) {
        if (g_drag.mode != DragState::NONE) {
            Window* w = g_drag.w;
            bool alive = false;
            for (auto& x : wins) if (x.get() == w) alive = true;
            if (!alive) { g_drag.mode = DragState::NONE; return; }
            Rect d = desktop();
            if (e.move || (e.buttonHeld && !e.up)) {
                switch (g_drag.mode) {
                case DragState::MOVE:
                    w->r.x = std::max(-w->r.w + 8, std::min(e.mx - g_drag.dx, d.right() - 8));
                    w->r.y = std::max(d.y, std::min(e.my - g_drag.dy, d.bottom() - 1));
                    w->zoomed = false;
                    break;
                case DragState::RESIZE:
                    w->r.w = std::max(16, std::min(e.mx - w->r.x + 1, d.right() - w->r.x));
                    w->r.h = std::max(4, std::min(e.my - w->r.y + 1, d.bottom() - w->r.y));
                    w->zoomed = false;
                    break;
                case DragState::VTHUMB: {
                    int total, pos, page;
                    if (w->vscroll(&total, &pos, &page)) {
                        int len = w->r.h - 2, click = std::max(1, std::min(e.my - w->r.y - 1, len - 2));
                        int maxPos = std::max(0, total - page);
                        w->setVScroll(len > 3 ? (click - 1) * maxPos / (len - 3) : pos);
                    }
                    break;
                }
                case DragState::HTHUMB: {
                    int total, pos, page;
                    if (w->hscroll(&total, &pos, &page)) {
                        int len = g_drag.dy, click = std::max(1, std::min(e.mx - g_drag.dx, len - 2));
                        int maxPos = std::max(0, total - page);
                        w->setHScroll(len > 3 ? (click - 1) * maxPos / (len - 3) : pos);
                    }
                    break;
                }
                case DragState::CONTENT: {
                    Rect in = w->inner();
                    w->mouseContent(e, e.mx - in.x, e.my - in.y, true);
                    break;
                }
                default: break;
                }
            }
            if (e.up || !e.buttonHeld) {
                if (g_drag.mode == DragState::CONTENT) {
                    Rect in = w->inner();
                    Event u = e;
                    w->mouseContent(u, e.mx - in.x, e.my - in.y, false);
                }
                g_drag.mode = DragState::NONE;
            }
            return;
        }
        if (e.down && e.my == 0) {
            int i = menu.itemAt(e.mx);
            if (i >= 0) { int c = menu.run(i, true, &e); if (c) execute(c); }
            return;
        }
        if (e.down && e.my == g_scr.h - 1) {
            for (auto& it : g_statusItems)
                if (e.mx >= it.x0 && e.mx < it.x1) {
                    Event k;
                    k.type = Event::KEY; k.key = it.key; k.mods = it.mods;
                    handleEvent(k);
                    return;
                }
            return;
        }
        Window* w = windowAt(e.mx, e.my);
        if (!w) return;
        if (e.down && w != active()) activate(w);
        mouseOnWindow(w, e);
        return;
    }
    if (e.type != Event::KEY) return;
    if (globalKey(e)) return;
    Window* w = active();
    if (!w) return;
    int r = w->key(e);
    if (r > 1) execute(r);
}

bool App::globalKey(const Event& e) {
    int k = e.key, m = e.mods;
    auto run = [&](int c) { if (enabled(c)) execute(c); else if (c >= cmInspect && c <= cmBreakpoints) execute(c); return true; };
    if (m == 0) {
        switch (k) {
        case K_F10: { int c = menu.run(0, false); if (c) execute(c); return true; }
        case K_F1:
            if (active() && active()->kind() == WK_HELP) return run(cmHelpOnHelp);
            return run(cmHelpContents);
        case K_F2: return run(cmSave);
        case K_F3: return run(cmOpen);
        case K_F4: return run(cmGotoCursor);
        case K_F5: return run(cmZoom);
        case K_F6: return run(cmNextWin);
        case K_F7: return run(cmTrace);
        case K_F8: return run(cmStep);
        case K_F9: return run(cmMake);
        case K_ESC:
            if (active() && active()->kind() == WK_HELP) return run(cmCloseWin);
            return false;
        }
        return false;
    }
    if (m == M_ALT) {
        switch (k) {
        case 'X': return run(cmExit);
        case K_F1: return run(cmPrevTopic);
        case K_F3: return run(cmCloseWin);
        case K_F4: return run(cmInspect);
        case K_F5: return run(cmUserScreen);
        case K_F7: return run(cmPrevMsg);
        case K_F8: return run(cmNextMsg);
        case K_F9: return run(cmCompile);
        case K_F10: {
            EditWindow* ew = activeEditor();
            if (ew) {
                Event fake; fake.type = Event::MOUSE; fake.down = true; fake.right = true;
                Rect in = ew->inner();
                fake.mx = in.x + ew->ed.curVCol - ew->ed.leftCol; fake.my = in.y + ew->ed.curLine - ew->ed.topLine;
                mouseOnWindow(ew, fake);
            }
            return true;
        }
        case K_BS: return false;
        case '0': return run(cmListWin);
        case ' ': { int c = menu.run(0, true); if (c) execute(c); return true; }
        }
        if (k >= '1' && k <= '9') {
            for (auto& w : wins) if (w->number == k - '0') { activate(w.get()); return true; }
            return true;
        }
        if (k < 256) {
            int i = menu.findHot(toupper(k));
            if (i >= 0) { int c = menu.run(i, true); if (c) execute(c); return true; }
        }
        return false;
    }
    if (m == M_CTRL) {
        switch (k) {
        case K_F1: return run(cmTopicSearch);
        case K_F2: return run(cmReset);
        case K_F3: return run(cmCallStack);
        case K_F4: return run(cmEvaluate);
        case K_F5: return run(cmSizeMove);
        case K_F7: return run(cmAddWatch);
        case K_F8: return run(cmBreakpoint);
        case K_F9: return run(cmRun);
        case K_INS: return run(cmCopy);
        case K_DEL: return run(cmClear);
        }
        return false;
    }
    if (m == M_SHIFT) {
        switch (k) {
        case K_F1: return run(cmHelpIndex);
        case K_F6: return run(cmPrevWin);
        case K_INS: return run(cmPaste);
        case K_DEL: return run(cmCut);
        }
        return false;
    }
    return false;
}

bool App::enabled(int c) {
    EditWindow* ew = activeEditor();
    Pos a, b;
    switch (c) {
    case cmSave: case cmSaveAs: case cmPrint:
        return ew && !ew->isClipboard;
    case cmFind: case cmReplace: case cmGotoLine: case cmLocateFunc: case cmMatchPair: case cmSelectAll:
        return ew != nullptr;
    case cmSearchAgain: return ew && findValid;
    case cmUndo: return ew && !ew->ed.undoStack.empty();
    case cmRedo: return ew && !ew->ed.redoStack.empty();
    case cmCut: case cmClear: return ew && !ew->ed.readOnly && ew->ed.selection(&a, &b);
    case cmCopy: return ew && ew->ed.selection(&a, &b);
    case cmPaste: return ew && !ew->ed.readOnly;
    case cmCopyExample: { Window* w = active(); return w && w->kind() == WK_HELP && !static_cast<HelpWindow*>(w)->example.empty(); }
    case cmSaveAll: for (auto& w : wins) if (w->kind() == WK_EDIT && static_cast<EditWindow*>(w.get())->ed.modified) return true; return false;
    case cmCompile: return topEditor() != nullptr;
    case cmMake: case cmLink: case cmBuild: case cmRun: return prj.open() || topEditor() != nullptr;
    case cmPrevMsg: case cmNextMsg: { MessageWindow* m = messageWindow(false); return m && !m->msgs.empty(); }
    case cmRemoveMsgs: { MessageWindow* m = messageWindow(false); return m && !m->msgs.empty(); }
    case cmReset: return dbgs.running;
    case cmGotoCursor: return ew != nullptr && !ew->path.empty();
    case cmTrace: case cmStep: return prj.open() || topEditor() != nullptr || dbgs.running;
    case cmInspect: case cmEvaluate: case cmCallStack: return dbgs.running;
    case cmBreakpoint: return ew != nullptr && !ew->path.empty();
    case cmAddWatch: case cmBreakpoints: case cmWatchWin: case cmRegisterWin: return true;
    case cmClosePrj: case cmAddItem: case cmProjectWin: return prj.open();
    case cmDelItem: return prj.open() && !prj.files.empty();
    case cmSizeMove: case cmZoom: case cmCloseWin: return active() != nullptr;
    case cmTile: case cmCascade: case cmCloseAll: case cmListWin: return !wins.empty();
    case cmNextWin: case cmPrevWin: return wins.size() > 1;
    case cmPrevTopic: { HelpWindow* h = helpWindow(false); return h && !h->history.empty(); }
    }
    if (c >= cmRecent0 && c <= cmRecent9) return c - cmRecent0 < (int)set.recent.size();
    return true;
}

// ---------------------------------------------------------------- command dispatch
void App::execute(int c) {
    EditWindow* ew = activeEditor();
    if (c >= cmRecent0 && c <= cmRecent9) {
        size_t i = c - cmRecent0;
        if (i < set.recent.size()) openFile(set.recent[i]);
        return;
    }
    if (debugCommand(c)) return;
    switch (c) {
    case cmAbout: about(); break;
    case cmClearDesktop:
        while (!wins.empty()) if (!closeWindow(wins.back().get())) break;
        set.findHistory.clear(); set.replaceHistory.clear(); set.openHistory.clear();
        break;
    case cmRepaint: break;
    case cmNew: newEditor(); break;
    case cmOpenAtCursor: {
        if (!ew) break;
        std::smatch mm;
        std::regex inc("^\\s*#\\s*include\\s*[<\"]([^>\"]+)[>\"]");
        const std::string& ln = ew->ed.lines[ew->ed.curLine];
        if (!std::regex_search(ln, mm, inc)) { messageBox("The cursor is not on an #include line.", mbOK, "Open File"); break; }
        std::string name = mm[1].str();
        std::vector<std::string> dirs;
        if (!ew->path.empty()) dirs.push_back(dirOf(ew->path));
        std::stringstream ss(set.includeDirs);
        std::string one;
        while (std::getline(ss, one, ';')) if (!trim(one).empty()) dirs.push_back(trim(one));
        dirs.push_back(joinPath(home, "include"));
        for (auto& d : dirs) if (exists(joinPath(d, name))) { openFile(joinPath(d, name)); return; }
        messageBox("\x03Unable to find include file\n\x03" + name, mbOK, "Open File");
        break;
    }
    case cmOpen: {
        int cmd = 0;
        std::string p = fileDialog("Open a File", "*.c*;*.h", false, &cmd);
        if (!p.empty()) openFile(p, cmd == cmReplaceFile);
        break;
    }
    case cmSave: if (ew) saveEditor(ew, false); break;
    case cmSaveAs: if (ew) saveEditor(ew, true); break;
    case cmSaveAll: saveAll(); break;
    case cmChDir: changeDir(); break;
    case cmPrint: case cmPrintBlock:
        messageBox("\x03Printing is not supported.\n\x03Use Ctrl+K W to write the block to a file.", mbOK, "Print");
        break;
    case cmShell: shell(); break;
    case cmExit: {
        for (auto& w : wins)
            if (w->kind() == WK_EDIT && !confirmClose(static_cast<EditWindow*>(w.get()))) return;
        for (auto& w : wins) if (w->kind() == WK_EDIT) static_cast<EditWindow*>(w.get())->ed.modified = false;
        if (set.autoSaveDesktop && !scripted) saveDesktop();
        quit = true;
        break;
    }
    case cmUndo: if (ew) ew->ed.undo(); break;
    case cmRedo: if (ew) ew->ed.redo(); break;
    case cmCut: if (ew) { std::string t = ew->ed.selectedText(); if (!t.empty()) { setClipboard(t); ew->ed.newGroup(); ew->ed.deleteSelection(); } } break;
    case cmCopy: if (ew) { std::string t = ew->ed.selectedText(); if (!t.empty()) setClipboard(t); } break;
    case cmPaste: if (ew) { std::string t = getClipboard(); ew->ed.paste(t); } break;
    case cmClear: if (ew) { ew->ed.newGroup(); ew->ed.deleteSelection(); } break;
    case cmSelectAll: if (ew) ew->ed.selectAll(); break;
    case cmCopyExample: { HelpWindow* h = helpWindow(false); if (h) setClipboard(h->example); break; }
    case cmShowClip: {
        for (auto& w : wins)
            if (w->kind() == WK_EDIT && static_cast<EditWindow*>(w.get())->isClipboard) {
                EditWindow* cw = static_cast<EditWindow*>(w.get());
                cw->ed.setText(getClipboard());
                cw->ed.modified = false;
                activate(cw);
                return;
            }
        EditWindow* cw = new EditWindow();
        cw->isClipboard = true;
        cw->ed.readOnly = true;
        cw->ed.setText(getClipboard());
        cw->ed.modified = false;
        Rect d = desktop();
        cw->r = Rect(d.x + 4, d.y + 3, d.w - 8, d.h - 6);
        addWindow(cw, true);
        break;
    }
    case cmFind: if (findDialog(false)) doFind(false); break;
    case cmReplace: if (findDialog(true)) doReplace(); break;
    case cmSearchAgain: if (find.replaceWith.empty() || !findValid) doFind(true); else doReplace(); break;
    case cmGotoLine: gotoLine(); break;
    case cmPrevMsg: nextMessage(-1); break;
    case cmNextMsg: nextMessage(1); break;
    case cmLocateFunc: locateFunction(); break;
    case cmMatchPair: if (ew) ew->ed.matchBrace(); break;
    case cmRun: runProgram(); break;
    case cmArgs: inputBox("Program Arguments", "~A~rguments", set.runArgs, &set.argHistory); break;
    case cmCompile: build(true, true); break;
    case cmMake: build(false, false); break;
    case cmLink: case cmBuild: build(false, true); break;
    case cmInfo: compileInfo(); break;
    case cmRemoveMsgs: { MessageWindow* m = messageWindow(false); if (m) { m->msgs.clear(); m->sel = m->top = 0; } break; }
    case cmOpenPrj: {
        std::string p = fileDialog("Open Project File", "*.prj", true);
        if (!p.empty()) {
            if (extOf(p).empty()) p += ".prj";
            openProject(p);
        }
        break;
    }
    case cmClosePrj: closeProject(); break;
    case cmAddItem: addProjectItem(); break;
    case cmDelItem: {
        ProjectWindow* pw = projectWindow(false);
        deleteProjectItem(pw ? pw->sel : (int)prj.files.size() - 1);
        break;
    }
    case cmOptCompiler: optCompiler(); break;
    case cmOptLinker: optLinker(); break;
    case cmOptDirs: optDirs(); break;
    case cmOptPrefs: optPrefs(); break;
    case cmOptEditor: optEditor(); break;
    case cmOptRun: optRun(); break;
    case cmOptSave: saveConfig(); if (prj.open()) saveProject(); messageBox("\x03Options saved to\n\x03" + (prj.open() ? prj.path : configPath), mbOK); break;
    case cmSizeMove: sizeMove(active()); break;
    case cmZoom: zoom(active()); break;
    case cmTile: tile(); break;
    case cmCascade: cascade(); break;
    case cmNextWin:
        if (wins.size() > 1) { std::unique_ptr<Window> p = std::move(wins.back()); wins.pop_back(); wins.insert(wins.begin(), std::move(p)); }
        break;
    case cmPrevWin:
        if (wins.size() > 1) activate(wins.front().get());
        break;
    case cmCloseWin: closeWindow(active()); break;
    case cmCloseAll: while (!wins.empty()) if (!closeWindow(wins.back().get())) break; break;
    case cmMessageWin: activate(messageWindow(true)); break;
    case cmProjectWin: if (prj.open()) activate(projectWindow(true)); break;
    case cmUserScreen: userScreen(); break;
    case cmListWin: windowList(); break;
    case cmHelpContents: showHelp("Contents"); break;
    case cmHelpIndex: helpIndex(); break;
    case cmTopicSearch: topicSearch(); break;
    case cmPrevTopic: {
        HelpWindow* h = helpWindow(false);
        if (h && !h->history.empty()) {
            auto t = h->history.back();
            h->history.pop_back();
            h->show(t.first, false);
            h->top = t.second;
            activate(h);
        }
        break;
    }
    case cmHelpOnHelp: showHelp("Help on help"); break;
    case cmHelpKeyboard: showHelp("Keyboard"); break;
    case cmReadBlock: {
        if (!ew || ew->ed.readOnly) break;
        std::string p = fileDialog("Read Block From File", "*.*", false);
        if (p.empty()) break;
        Editor tmp;
        std::string err;
        if (!tmp.load(p, &err)) { messageBox(err, mbOK, "Error"); break; }
        std::string t;
        for (size_t i = 0; i < tmp.lines.size(); i++) t += (i ? "\n" : "") + tmp.lines[i];
        ew->ed.newGroup();
        Pos at = ew->ed.materialize();
        Pos end = ew->ed.insert(at, t);
        ew->ed.hasSel = true;
        ew->ed.blockHidden = false;
        ew->ed.stickySel = true;
        ew->ed.selALine = at.line; ew->ed.selAVCol = ew->ed.vcolOf(at.line, at.col);
        ew->ed.selBLine = end.line; ew->ed.selBVCol = ew->ed.vcolOf(end.line, end.col);
        break;
    }
    case cmWriteBlock: {
        if (!ew) break;
        std::string t = ew->ed.selectedText();
        if (t.empty()) { messageBox("No block is marked.", mbOK, "Write Block"); break; }
        std::string p = fileDialog("Write Block To File", "*.*", true);
        if (p.empty()) break;
        if (exists(p) && messageBox("\x03" + fileName(p) + " already exists.\n\x03Overwrite?", mbYesNo, "Confirm") != cmYes) break;
        Editor tmp;
        tmp.crlf = ew->ed.crlf;
        tmp.setText(t);
        bool bak = g_edOpts.backupFiles;
        g_edOpts.backupFiles = false;
        std::string err;
        if (!tmp.save(p, &err)) messageBox(err, mbOK, "Error");
        g_edOpts.backupFiles = bak;
        break;
    }
    }
}

// ---------------------------------------------------------------- files
EditWindow* App::findEditor(const std::string& path) {
    std::string a = absPath(path);
    for (auto& w : wins)
        if (w->kind() == WK_EDIT) {
            EditWindow* e = static_cast<EditWindow*>(w.get());
#ifdef _WIN32
            if (!e->path.empty() && toLowerStr(e->path) == toLowerStr(a)) return e;
#else
            if (!e->path.empty() && e->path == a) return e;
#endif
        }
    return nullptr;
}

static void placeEditor(App* app, EditWindow* w) {
    Rect d = app->desktop();
    int n = 0;
    for (auto& x : app->wins) if (x->kind() == WK_EDIT) n++;
    w->r = d;
    (void)n;
}

EditWindow* App::newEditor() {
    EditWindow* w = new EditWindow();
    char buf[32];
    snprintf(buf, sizeof buf, "NONAME%02d.CPP", untitledCount++ % 100);
    w->untitledName = buf;
    w->ed.crlf = true;
#ifndef _WIN32
    w->ed.crlf = false;
#endif
    placeEditor(this, w);
    addWindow(w, true);
    return w;
}

EditWindow* App::openFile(const std::string& path0, bool replaceActive) {
    std::string path = absPath(path0);
    if (EditWindow* e = findEditor(path)) { activate(e); return e; }
    if (isDir(path)) { messageBox("\x03" + path + "\n\x03is a directory.", mbOK, "Error"); return nullptr; }
    EditWindow* w = nullptr;
    EditWindow* cur = activeEditor();
    if (replaceActive && cur && !cur->isClipboard) {
        if (!confirmClose(cur)) return nullptr;
        w = cur;
        w->ed = Editor();
    } else {
        // reuse an empty, unmodified untitled window
        if (cur && cur->path.empty() && !cur->isClipboard && !cur->ed.modified && cur->ed.lineCount() == 1 && cur->ed.lines[0].empty()) w = cur;
        else {
            w = new EditWindow();
            placeEditor(this, w);
            addWindow(w, true);
        }
    }
    w->path = path;
    if (exists(path)) {
        std::string err;
        if (!w->ed.load(path, &err)) messageBox(err, mbOK, "Error");
    } else {
#ifndef _WIN32
        w->ed.crlf = false;
#endif
    }
    std::string e = extOf(path);
    w->ed.highlight = e == ".c" || e == ".cpp" || e == ".h" || e == ".hpp" || e == ".cxx" || e == ".cc" || e == ".hxx" || e == ".asm" || e == ".inc" || e.empty();
    w->ed.asmSyntax = e == ".asm" || e == ".inc";
    auto bp = closedBreakpoints.find(path);
    if (bp != closedBreakpoints.end()) { w->ed.bpLines = bp->second; closedBreakpoints.erase(bp); }
    addRecent(path);
    return w;
}

bool App::saveEditor(EditWindow* w, bool askName) {
    if (w->isClipboard) return false;
    if (askName || w->path.empty()) {
        std::string p = fileDialog("Save File As", "*.c*;*.h;*.asm", true);
        if (p.empty()) return false;
        if (extOf(p).empty() && w->path.empty()) p += ".cpp";
        if (exists(p) && absPath(p) != w->path &&
            messageBox("\x03" + fileName(p) + " already exists.\n\x03Overwrite?", mbYesNo, "Confirm") != cmYes)
            return false;
        w->path = absPath(p);
        std::string e = extOf(p);
        w->ed.highlight = e == ".c" || e == ".cpp" || e == ".h" || e == ".hpp" || e == ".cxx" || e == ".cc" || e == ".asm" || e == ".inc" || e.empty();
        w->ed.asmSyntax = e == ".asm" || e == ".inc";
        addRecent(w->path);
    }
    std::string err;
    if (!w->ed.save(w->path, &err)) { messageBox(err, mbOK, "Error"); return false; }
    return true;
}

bool App::saveAll() {
    for (auto& w : wins)
        if (w->kind() == WK_EDIT) {
            EditWindow* e = static_cast<EditWindow*>(w.get());
            if (e->ed.modified && !e->isClipboard && !saveEditor(e, false)) return false;
        }
    return true;
}

bool App::confirmClose(EditWindow* w) {
    if (!w->ed.modified || w->isClipboard) return true;
    int r = messageBox("\x03" + w->displayName() + "\n\x03has been modified. Save?", mbYesNoCancel, "Confirm");
    if (r == cmYes) return saveEditor(w, false);
    if (r == cmNo) { w->ed.modified = false; return true; }
    return false;
}

void App::addRecent(const std::string& path) {
    auto& r = set.recent;
    r.erase(std::remove(r.begin(), r.end(), path), r.end());
    r.insert(r.begin(), path);
    if (r.size() > 9) r.resize(9);
    buildMenu();
}

void App::changeDir() {
    std::string d = currentDir();
    if (!inputBox("Change Directory", "~D~irectory name", d, &set.openHistory)) return;
    if (!setCurrentDir(d)) messageBox("\x03Invalid directory:\n\x03" + d, mbOK, "Error");
}

// ---------------------------------------------------------------- misc
void App::userScreen() { if (!dosUserScreen(true)) g_term->showUserScreen(); }

void App::shell() {
#ifdef _WIN32
    const char* c = getenv("COMSPEC");
    std::string cmd = c ? c : "cmd.exe";
#else
    const char* c = getenv("SHELL");
    std::string cmd = c ? c : "/bin/sh";
#endif
    std::string err;
    g_term->runProgram(cmd, currentDir(), &err);
    if (!err.empty()) messageBox(err, mbOK, "Error");
}

void App::setClipboard(const std::string& s) {
    clip = s;
    g_term->setClipboard(s);
}

std::string App::getClipboard() {
    std::string t;
    if (g_term->getClipboard(&t) && !t.empty()) return t;
    return clip;
}

void App::about() {
    Dialog d(46, 14, "About");
    d.add(new StaticText(Rect(2, 2, 42, 8),
                         "\x03RetroC IDE\n\x03Version 0.4\n\n\x03" "A Turbo C / Borland C++ compatible\n\x03"
                         "development environment for\n\x03" "16-bit DOS and Windows x64\n\n\x03" "RetroC compiler: " + fileName(rccPath)));
    d.add(new Button(18, 11, 10, "O~K~", cmOK, true));
    d.run();
}

} // namespace ide
