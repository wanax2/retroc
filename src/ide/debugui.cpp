// debugui.cpp - the integrated debugger's commands, windows and dialogs
#include "ide.h"
#include "dosemu.h"
#include <algorithm>

namespace ide {

static std::string cp437Clean(const std::string& s) {
    std::string r = s;
    for (auto& c : r) if (c == 0) c = ' ';
    return r;
}

// a copy of the DOS screen when the last program ended (Alt+F5 shows it)
static std::vector<uint8_t> g_lastDosText;
static int g_lastDosCurX = 0, g_lastDosCurY = 0;
static bool g_lastDosGraphics = false;

// ---------------------------------------------------------------- the DOS user screen
void App::drawDosScreen(Screen& s) {
    emu::DosMachine* m = dbgs.target ? dbgs.target->dos() : nullptr;
    const uint8_t* text = nullptr;
    int cx = 0, cy = 0;
    bool gfx = false;
    if (m) {
        text = &m->memory[m->videoBase()];
        cx = m->cursorCol(); cy = m->cursorRow();
        gfx = m->graphicsMode();
    } else if (!g_lastDosText.empty()) {
        text = g_lastDosText.data();
        cx = g_lastDosCurX; cy = g_lastDosCurY;
        gfx = g_lastDosGraphics;
    }
    s.clips.clear();
    s.fill(Rect(0, 0, s.w, s.h), ' ', 0x07);
    if (!text) return;
    if (gfx) {
        s.text(2, 1, "The program is in a graphics mode; its screen can't be shown here.", 0x07);
        s.text(2, 2, "Run it with Ctrl+F9 and no breakpoints to see it in DOSBox.", 0x07);
        s.hideCursor();
        return;
    }
    int rows = std::min(25, s.h), cols = std::min(80, s.w);
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            uint8_t ch = text[(y * 80 + x) * 2], at = text[(y * 80 + x) * 2 + 1];
            s.put(x, y, ch ? ch : ' ', at);
        }
    if (cx < cols && cy < rows) s.setCursor(cx, cy); else s.hideCursor();
}

bool App::dosUserScreen(bool untilKey) {
    if (dbgs.target && !dbgs.target->dos()) return false;
    bool have = (dbgs.target && dbgs.target->dos()) || !g_lastDosText.empty();
    if (!have) return false;
    drawDosScreen(g_scr);
    g_term->present(g_scr);
    if (untilKey) {
        for (;;) {
            Event e = g_term->poll(-1);
            if (e.type == Event::KEY || (e.type == Event::MOUSE && e.down)) break;
        }
        redraw();
    }
    return true;
}

static void saveDosScreen(dbg::Session& s) {
    emu::DosMachine* m = s.target ? s.target->dos() : nullptr;
    if (!m) return;
    uint32_t b = m->videoBase();
    g_lastDosText.assign(m->memory.begin() + b, m->memory.begin() + b + 80 * 25 * 2);
    g_lastDosCurX = m->cursorCol();
    g_lastDosCurY = m->cursorRow();
    g_lastDosGraphics = m->graphicsMode();
}

// ---------------------------------------------------------------- breakpoints
std::vector<std::pair<std::string, int>> App::allBreakpoints() {
    std::vector<std::pair<std::string, int>> r;
    for (auto& w : wins) {
        if (w->kind() != WK_EDIT) continue;
        EditWindow* e = static_cast<EditWindow*>(w.get());
        if (e->path.empty()) continue;
        for (int l : e->ed.bpLines) r.push_back({e->path, l});
    }
    for (auto& f : closedBreakpoints) for (int l : f.second) r.push_back({f.first, l});
    std::sort(r.begin(), r.end());
    return r;
}

std::set<uint64_t> App::resolveBreakpoints(std::string* warn) {
    std::set<uint64_t> out;
    for (auto& b : allBreakpoints()) {
        int fi = dbgs.info.fileIndex(b.first);
        if (!fi) continue;
        int line = b.second + 1;
        std::vector<uint64_t> a = dbgs.info.addrsOf(fi, line);
        if (a.empty()) {
            int nl = dbgs.info.nextCodeLine(fi, line, line + 40);
            if (nl) a = dbgs.info.addrsOf(fi, nl);
            else if (warn) *warn = fileName(b.first) + " line " + std::to_string(line) + " has no code";
        }
        out.insert(a.begin(), a.end());
    }
    return out;
}

void App::toggleBreakpoint() {
    EditWindow* e = activeEditor();
    if (!e || e->path.empty()) return;
    int l = e->ed.curLine;
    if (e->ed.bpLines.count(l)) e->ed.bpLines.erase(l);
    else e->ed.bpLines.insert(l);
    if (dbgs.running) dbgs.breakAddrs = resolveBreakpoints(nullptr);
}

void App::breakpointsDialog() {
    for (;;) {
        auto bps = allBreakpoints();
        Dialog d(66, 17, "Breakpoints");
        ListBox* lb = d.add(new ListBox(Rect(2, 2, 61, 9)));
        for (auto& b : bps) {
            char buf[32];
            snprintf(buf, sizeof buf, "%6d", b.second + 1);
            lb->items.push_back(std::string(buf) + "  " + b.first);
        }
        if (bps.empty()) lb->items.push_back("  (no breakpoints)");
        d.add(new Label(2, 1, "  Line  File", lb));
        enum { cmDel = 300, cmView, cmClearAll };
        d.add(new Button(2, 13, 12, "~D~elete", cmDel));
        d.add(new Button(16, 13, 12, "~V~iew", cmView));
        d.add(new Button(30, 13, 14, "~C~lear all", cmClearAll));
        d.add(new Button(46, 13, 10, "O~K~", cmOK, true));
        int r = d.run();
        if (r == cmDel && !bps.empty() && lb->sel < (int)bps.size()) {
            auto& b = bps[lb->sel];
            EditWindow* e = findEditor(b.first);
            if (e) e->ed.bpLines.erase(b.second);
            else { closedBreakpoints[b.first].erase(b.second); if (closedBreakpoints[b.first].empty()) closedBreakpoints.erase(b.first); }
            continue;
        }
        if (r == cmClearAll) {
            for (auto& w : wins) if (w->kind() == WK_EDIT) static_cast<EditWindow*>(w.get())->ed.bpLines.clear();
            closedBreakpoints.clear();
            continue;
        }
        if (r == cmView && !bps.empty() && lb->sel < (int)bps.size()) {
            EditWindow* e = openFile(bps[lb->sel].first);
            if (e) { e->ed.moveTo(bps[lb->sel].second, 0, false); e->ed.ensureVisible(); }
        }
        break;
    }
    if (dbgs.running) dbgs.breakAddrs = resolveBreakpoints(nullptr);
}

// ---------------------------------------------------------------- execution bar
void App::clearExecBar() {
    for (auto& w : wins) if (w->kind() == WK_EDIT) static_cast<EditWindow*>(w.get())->ed.execLine = -1;
}

void App::showExecBar() {
    clearExecBar();
    std::string file;
    int line;
    if (!dbgs.sourcePos(&file, &line)) return;
    EditWindow* w = findEditor(file);
    if (!w) {
        if (!exists(file)) return;
        w = openFile(file);
    }
    if (!w) return;
    activate(w);
    w->ed.execLine = line - 1;
    w->ed.clearSel();
    w->ed.moveTo(line - 1, 0, false);
    // keep the bar away from the window edges
    if (w->ed.curLine < w->ed.topLine + 2 || w->ed.curLine > w->ed.topLine + w->ed.viewH - 3)
        w->ed.scrollTo(std::max(0, line - 1 - w->ed.viewH / 3), w->ed.leftCol);
    w->ed.ensureVisible();
}

void App::debugReset() {
    if (dbgs.running) saveDosScreen(dbgs);
    dbgs.stop();
    clearExecBar();
}

bool App::debugSourceChanged() {
    if (!dbgs.running) return false;
    long long exeTime = fileTime(dbgs.exe);
    for (auto& w : wins) {
        if (w->kind() != WK_EDIT) continue;
        EditWindow* e = static_cast<EditWindow*>(w.get());
        if (e->path.empty() || !dbgs.info.fileIndex(e->path)) continue;
        if (e->ed.modified || fileTime(e->path) > exeTime) return true;
    }
    return false;
}

void App::debugOutcome(dbg::Session::Outcome o) {
    switch (o) {
    case dbg::Session::STOPPED:
    case dbg::Session::INTERRUPTED: {
        showExecBar();
        std::string f;
        int l;
        if (!dbgs.sourcePos(&f, &l) && o == dbg::Session::INTERRUPTED)
            messageBox("\x03The program was stopped in code that\n\x03has no debug information.\n\n\x03Press F7 or F8 to continue.", mbOK, "Debug");
        break;
    }
    case dbg::Session::EXITED: {
        int code = dbgs.exitCode;
        saveDosScreen(dbgs);
        dbgs.stop();
        clearExecBar();
        redraw();
        messageBox("\x03Program terminated with exit code " + std::to_string(code), mbOK, "Information");
        break;
    }
    case dbg::Session::FAILED: {
        std::string err = dbgs.lastError;
        saveDosScreen(dbgs);
        dbgs.stop();
        clearExecBar();
        redraw();
        messageBox(err.empty() ? std::string("The program stopped") : err, mbOK, "Debug");
        break;
    }
    }
}

bool App::debugStart(bool* stopped) {
    *stopped = false;
    if (dbgs.running) return true;
    if (!set.sourceDebug) {
        if (messageBox("\x03Source debugging is off.\n\x03Turn it on and rebuild the program?", mbYesNo, "Debug") != cmYes) return false;
        set.sourceDebug = true;
    }
    buildNoWait = true;
    bool built = build(false, false);
    buildNoWait = false;
    if (!built) return false;
    std::string err;
    if (!dbgs.start(lastExe, set.runArgs, set.target == 1, &err)) {
        messageBox(err, mbOK, "Debug");
        return false;
    }
    if (set.target == 1) {
        g_lastDosText.clear();
        // a Windows program uses the real console: give it the console while it runs
        dbgs.idle = [this]() -> bool {
            if (!winUserMode && !scripted) { g_term->userMode(true); winUserMode = true; }
            return true;
        };
        dbgs.waitKey = nullptr;
        dbgs.breakAddrs = resolveBreakpoints(nullptr);
        return true;
    }
    dbgs.idle = [this]() -> bool {
        if (scripted) return true;
        emu::DosMachine* m = dbgs.target ? dbgs.target->dos() : nullptr;
        static uint64_t shown = ~0ULL;
        if (m && m->screenVersion != shown) { shown = m->screenVersion; drawDosScreen(g_scr); g_term->present(g_scr); }
        for (int i = 0; i < 64; i++) {
            Event e = g_term->poll(0);
            if (e.type != Event::KEY) break;
            if (e.key == K_BREAK) return false;
            if (m) { uint16_t k = dbg::biosKey(e.key, e.mods); if (k) m->pushKey(k); }
        }
        return true;
    };
    dbgs.waitKey = [this]() -> bool {
        emu::DosMachine* m = dbgs.target ? dbgs.target->dos() : nullptr;
        if (m) { drawDosScreen(g_scr); g_term->present(g_scr); }
        for (;;) {
            Event e = g_term->poll(-1);
            if (e.type != Event::KEY) continue;
            if (e.key == K_BREAK) return false;
            if (m) { uint16_t k = dbg::biosKey(e.key, e.mods); if (k) { m->pushKey(k); return true; } }
            else return true;
        }
    };
    dbgs.breakAddrs = resolveBreakpoints(nullptr);
    return true;
}

bool App::debugCommand(int c) {
    switch (c) {
    case cmRun: case cmTrace: case cmStep: case cmGotoCursor: break;
    case cmReset:
        if (dbgs.running) debugReset();
        return true;
    case cmBreakpoint: toggleBreakpoint(); return true;
    case cmBreakpoints: breakpointsDialog(); return true;
    case cmAddWatch: addWatch(); return true;
    case cmEvaluate: evaluateDialog(); return true;
    case cmCallStack: callStackDialog(); return true;
    case cmInspect: inspect(); return true;
    case cmWatchWin: activate(watchWindow(true)); return true;
    case cmRegisterWin: activate(registerWindow(true)); return true;
    case cmOptDebugger: optDebugger(); return true;
    default: return false;
    }
    // execution commands
    if (dbgs.running && debugSourceChanged()) {
        int r = messageBox("\x03Source modified, rebuild?", mbYesNo, "Debug");
        if (r == cmYes) debugReset();
    }
    if (c == cmRun && !dbgs.running) {
        bool wantDebug = !allBreakpoints().empty() || (set.target == 0 && trim(set.dosRunner).empty());
        if (!wantDebug) { runProgram(); return true; }
    }
    bool fresh = !dbgs.running;
    bool stopped = false;
    if (fresh && !debugStart(&stopped)) return true;
    dbgs.breakAddrs = resolveBreakpoints(nullptr);
    dbg::Session::Outcome o;
    if (c == cmRun) o = dbgs.run({});
    else if (c == cmGotoCursor) {
        EditWindow* e = activeEditor();
        int fi = e ? dbgs.info.fileIndex(e->path) : 0;
        std::vector<uint64_t> a;
        if (fi) {
            int line = e->ed.curLine + 1;
            a = dbgs.info.addrsOf(fi, line);
            if (a.empty()) { int nl = dbgs.info.nextCodeLine(fi, line, line + 40); if (nl) a = dbgs.info.addrsOf(fi, nl); }
        }
        if (a.empty()) {
            if (fresh) debugReset();
            messageBox("\x03There is no code at the cursor\n\x03(or the file has no debug information).", mbOK, "Go to Cursor");
            return true;
        }
        o = dbgs.run(std::set<uint64_t>(a.begin(), a.end()));
    } else if (fresh) o = dbgs.runToMain();
    else o = dbgs.stepLine(c == cmTrace);
    if (winUserMode) { g_term->userMode(false); winUserMode = false; redraw(); }
    debugOutcome(o);
    return true;
}

// ---------------------------------------------------------------- watches
WatchWindow* App::watchWindow(bool create) {
    for (auto& w : wins) if (w->kind() == WK_WATCH) return static_cast<WatchWindow*>(w.get());
    if (!create) return nullptr;
    WatchWindow* w = new WatchWindow();
    Rect d = desktop();
    w->r = Rect(d.x, d.bottom() - 6, d.w, 6);
    // editors that reach into the bottom rows give them up, like the original IDE
    for (auto& x : wins)
        if (x->kind() == WK_EDIT && x->r.bottom() > w->r.y && x->r.y < w->r.y - 3) { x->r.h = w->r.y - x->r.y; x->zoomed = false; }
    addWindow(w, false);
    // keep the editor active
    if (EditWindow* e = topEditor()) activate(e);
    return w;
}

void App::addWatch() {
    std::string expr;
    if (EditWindow* e = activeEditor()) expr = wordAt(e->ed.lines[e->ed.curLine], e->ed.colOf(e->ed.curLine, e->ed.curVCol));
    static std::vector<std::string> hist;
    if (!inputBox("Add Watch", "~W~atch expression", expr, &hist)) return;
    if (trim(expr).empty()) return;
    watches.push_back(trim(expr));
    WatchWindow* w = watchWindow(true);
    w->sel = (int)watches.size() - 1;
}

void WatchWindow::drawContent(Screen& s, const Rect& in, bool active) {
    App& A = *g_app;
    viewH = in.h;
    s.fill(in, ' ', col::MsgBack);
    for (int row = 0; row < in.h; row++) {
        int i = top + row;
        if (i >= (int)A.watches.size()) break;
        std::string v = A.dbgs.running ? A.dbgs.evalText(A.watches[i], A.dbgs.cur) : "Undefined: no program is running";
        std::string t = " " + A.watches[i] + ": " + v;
        uint8_t at = (i == sel && active) ? col::MsgSel : col::MsgBack;
        s.fill(Rect(in.x, in.y + row, in.w, 1), ' ', at);
        s.text(in.x, in.y + row, cp437Clean(t), at, in.w);
    }
}

int WatchWindow::key(const Event& e) {
    App& A = *g_app;
    int n = (int)A.watches.size();
    if (e.mods == 0) {
        switch (e.key) {
        case K_UP: if (sel > 0) sel--; break;
        case K_DOWN: if (sel + 1 < n) sel++; break;
        case K_HOME: sel = 0; break;
        case K_END: sel = std::max(0, n - 1); break;
        case K_INS: A.addWatch(); return 1;
        case K_DEL: if (sel < n) { A.watches.erase(A.watches.begin() + sel); if (sel >= (int)A.watches.size() && sel > 0) sel--; } return 1;
        case K_ENTER:
            if (sel < n) {
                std::string ex = A.watches[sel];
                if (inputBox("Edit Watch", "~W~atch expression", ex) && !trim(ex).empty()) A.watches[sel] = trim(ex);
            }
            return 1;
        default: return 0;
        }
        if (sel < top) top = sel;
        if (sel >= top + viewH) top = sel - viewH + 1;
        return 1;
    }
    return 0;
}

void WatchWindow::mouseContent(const Event& e, int lx, int ly, bool drag) {
    (void)lx; (void)drag;
    int i = top + ly;
    if (i < (int)g_app->watches.size()) sel = i;
    if (e.dbl) key([] { Event k; k.type = Event::KEY; k.key = K_ENTER; return k; }());
}

bool WatchWindow::vscroll(int* total, int* pos, int* page) {
    *total = (int)g_app->watches.size(); *pos = top; *page = viewH;
    return true;
}

// ---------------------------------------------------------------- registers
RegisterWindow* App::registerWindow(bool create) {
    for (auto& w : wins) if (w->kind() == WK_REGS) return static_cast<RegisterWindow*>(w.get());
    if (!create) return nullptr;
    RegisterWindow* w = new RegisterWindow();
    Rect d = desktop();
    w->r = Rect(d.right() - 16, d.y, 16, std::min(d.h, 22));
    addWindow(w, false);
    if (EditWindow* e = topEditor()) activate(e);
    return w;
}

void RegisterWindow::drawContent(Screen& s, const Rect& in, bool active) {
    (void)active;
    App& A = *g_app;
    s.fill(in, ' ', col::MsgBack);
    if (!A.dbgs.running || !A.dbgs.target) { s.text(in.x + 1, in.y, "(not running)", col::MsgBack, in.w - 1); return; }
    auto regs = A.dbgs.target->registers();
    int row = 0, colX = 0;
    for (auto& r : regs) {
        if (row >= in.h) break;
        std::string t = r.first + (r.first.size() == 1 ? "=" : " ") + r.second;
        if (r.first.size() == 1) {
            // flags: two per line
            s.text(in.x + 1 + colX, in.y + row, t, col::MsgBack, in.w - 1 - colX);
            if (colX == 0) colX = 5; else { colX = 0; row++; }
            continue;
        }
        if (colX) { colX = 0; row++; }
        s.text(in.x + 1, in.y + row, t, col::MsgBack, in.w - 1);
        row++;
    }
}

// ---------------------------------------------------------------- dialogs
void App::evaluateDialog() {
    std::string expr;
    if (EditWindow* e = activeEditor()) {
        Pos a, b;
        if (e->ed.selection(&a, &b) && a.line == b.line) expr = e->ed.selectedText();
        else expr = wordAt(e->ed.lines[e->ed.curLine], e->ed.colOf(e->ed.curLine, e->ed.curVCol));
    }
    static std::vector<std::string> hist;
    Dialog d(60, 14, "Evaluate and Modify");
    InputLine* in = d.add(new InputLine(Rect(3, 2, 54, 1), expr));
    in->history = &hist;
    d.add(new Label(2, 1, "~E~xpression", in));
    StaticText* res = d.add(new StaticText(Rect(3, 5, 54, 1), ""));
    res->attr = 0x1F;
    d.add(new Label(2, 4, "Result", nullptr));
    InputLine* nv = d.add(new InputLine(Rect(3, 8, 54, 1), ""));
    d.add(new Label(2, 7, "~N~ew value", nv));
    enum { cmEval = 310, cmModify };
    d.add(new Button(3, 10, 14, "E~v~aluate", cmEval, true));
    d.add(new Button(19, 10, 12, "~M~odify", cmModify));
    d.add(new Button(33, 10, 12, "Cancel", cmCancel));
    auto evaluate = [&]() {
        if (!dbgs.running) { res->text = "No program is running"; return; }
        std::string v = dbgs.evalText(in->value, dbgs.cur);
        res->text = cp437Clean(v);
        nv->set(v);
        if (!in->value.empty() && (hist.empty() || hist.front() != in->value)) hist.insert(hist.begin(), in->value);
    };
    d.onCommand = [&](Dialog&, int cmd) -> bool {
        if (cmd == cmEval) { evaluate(); return true; }
        if (cmd == cmModify) {
            if (!dbgs.running) { res->text = "No program is running"; return true; }
            std::string err;
            if (!dbgs.assign(in->value, nv->value, dbgs.cur, &err)) res->text = err;
            else res->text = cp437Clean(dbgs.evalText(in->value, dbgs.cur));
            return true;
        }
        return false;
    };
    if (!expr.empty()) evaluate();
    d.run();
}

void App::callStackDialog() {
    if (!dbgs.running) return;
    std::vector<dbg::Frame> frames = dbgs.callStack();
    Dialog d(60, 16, "Call Stack");
    ListBox* lb = d.add(new ListBox(Rect(2, 2, 55, 10)));
    for (auto& f : frames) lb->items.push_back(cp437Clean(dbgs.frameText(f)));
    if (frames.empty()) lb->items.push_back("(no function with debug information)");
    d.add(new Button(15, 13, 12, "~G~o to", cmOK, true));
    d.add(new Button(31, 13, 12, "Cancel", cmCancel));
    lb->onActivate = [&]() { d.end(cmOK); };
    if (d.run() != cmOK || lb->sel >= (int)frames.size()) return;
    const dbg::Frame& f = frames[lb->sel];
    // the caller frames' addresses are return addresses: look at the call instruction's line
    uint64_t a = lb->sel == 0 ? f.pc : f.pc - 1;
    const dbg::LineD* l = dbgs.info.lineAt(a);
    if (!l || l->file <= 0 || l->file >= (int)dbgs.info.files.size()) return;
    EditWindow* e = openFile(dbgs.info.files[l->file]);
    if (e) { e->ed.moveTo(l->line - 1, 0, false); e->ed.ensureVisible(); }
}

void App::inspect() {
    if (!dbgs.running) return;
    std::string expr;
    if (EditWindow* e = activeEditor()) expr = wordAt(e->ed.lines[e->ed.curLine], e->ed.colOf(e->ed.curLine, e->ed.curVCol));
    static std::vector<std::string> hist;
    if (!inputBox("Inspect", "~I~nspect", expr, &hist) || trim(expr).empty()) return;
    for (;;) {
        dbg::Value v;
        std::string err;
        if (!dbgs.evaluate(expr, dbgs.cur, &v, &err)) { messageBox(err, mbOK, "Inspect"); return; }
        auto f = dbgs.fields(v);
        Dialog d(64, 18, "Inspecting " + expr);
        ListBox* lb = d.add(new ListBox(Rect(2, 2, 59, 11)));
        size_t w = 0;
        for (auto& x : f) w = std::max(w, x.first.size());
        for (auto& x : f) lb->items.push_back(cp437Clean(x.first + std::string(w - x.first.size() + 2, ' ') + x.second));
        char addr[48];
        if (v.lvalue && v.reg.empty()) snprintf(addr, sizeof addr, "Address: %05llX", (unsigned long long)v.addr);
        else snprintf(addr, sizeof addr, "Not in memory");
        d.add(new StaticText(Rect(2, 1, 59, 1), addr));
        d.add(new Button(14, 14, 16, "~I~nspect item", cmYes));
        d.add(new Button(34, 14, 12, "Close", cmOK, true));
        lb->onActivate = [&]() { d.end(cmYes); };
        int r = d.run();
        if (r != cmYes || lb->sel >= (int)f.size() || f[lb->sel].first.empty()) return;
        const std::string& name = f[lb->sel].first;
        expr = name[0] == '[' ? "(" + expr + ")" + name : "(" + expr + ")." + name;
    }
}

void App::optDebugger() {
    Dialog d(52, 9, "Debugger");
    Cluster* c = d.add(new Cluster(Rect(3, 2, 44, 1), {"~S~ource debugging (debug information)"}, false));
    c->setChecked(0, set.sourceDebug);
    d.add(new StaticText(Rect(3, 3, 46, 2), "Programs are rebuilt with NAME.RDB beside them\nfor stepping, breakpoints and watches."));
    d.add(new Button(12, 6, 10, "O~K~", cmOK, true));
    d.add(new Button(26, 6, 12, "Cancel", cmCancel));
    if (d.run() == cmOK) set.sourceDebug = c->checked(0);
}

} // namespace ide
