// windows.cpp - IDE windows: frame drawing, edit, message, help and project windows
#include "ide.h"
#include <algorithm>
#include <cstring>

namespace ide {

// ---------------------------------------------------------------- frame
void Window::draw(Screen& s, bool active) {
    s.pushClip(Rect(0, 0, s.w, s.h));
    uint8_t fa = frameAttr(active);
    s.fill(r, ' ', backAttr());
    s.frame(r, fa, active);
    // title
    std::string t = title();
    int maxT = r.w - 16;
    if (maxT < 4) maxT = std::max(0, r.w - 4);
    if ((int)t.size() > maxT) t = ".." + t.substr(t.size() - std::max(0, maxT - 2));
    if (!t.empty()) {
        t = " " + t + " ";
        s.text(r.x + std::max(1, (r.w - (int)t.size()) / 2), r.y, t, fa);
    }
    if (number > 0 && number < 10 && r.w > 12) s.put(r.right() - (active ? 7 : 4), r.y, '0' + number, fa);
    if (active && r.w > 10) {
        s.put(r.x + 2, r.y, '[', fa);
        s.put(r.x + 3, r.y, box::SQUARE, iconAttr());
        s.put(r.x + 4, r.y, ']', fa);
        s.put(r.right() - 5, r.y, '[', fa);
        s.put(r.right() - 4, r.y, zoomed ? box::UPDOWN : box::ARROWUP, iconAttr());
        s.put(r.right() - 3, r.y, ']', fa);
    }
    std::string info = bottomInfo();
    int infoEnd = r.x + 2;
    if (!info.empty()) {
        s.text(r.x + 2, r.bottom() - 1, info, fa);
        infoEnd = r.x + 2 + (int)info.size();
    }
    if (active) {
        int total, pos, page;
        if (r.h > 4 && vscroll(&total, &pos, &page)) drawVScroll(s, r.right() - 1, r.y + 1, r.h - 2, total, pos, page, col::Scroll);
        int hx = std::max(infoEnd + 1, r.x + 18);
        if (r.right() - 2 - hx > 4 && hscroll(&total, &pos, &page)) drawHScroll(s, hx, r.bottom() - 1, r.right() - 2 - hx, total, pos, page, col::Scroll);
        s.put(r.right() - 1, r.bottom() - 1, box::SBR, iconAttr());
        s.put(r.right() - 2, r.bottom() - 1, box::SH, iconAttr());
    }
    Rect in = inner();
    s.pushClip(in);
    drawContent(s, in, active);
    s.popClip();
    s.popClip();
}

// ---------------------------------------------------------------- edit window
std::string EditWindow::displayName() const {
    if (isClipboard) return "Clipboard";
    if (path.empty()) return untitledName;
    std::string cwd = currentDir();
    if (!cwd.empty() && path.size() > cwd.size() + 1 && path.compare(0, cwd.size(), cwd) == 0 && (path[cwd.size()] == '/' || path[cwd.size()] == '\\'))
        return path.substr(cwd.size() + 1);
    return path;
}

std::string EditWindow::title() const { return displayName(); }

void EditWindow::drawContent(Screen& s, const Rect& in, bool active) {
    ed.draw(s, in, active);
}

std::string EditWindow::bottomInfo() const {
    std::string o;
    o += ed.modified ? "*" : std::string(1, (char)box::DH);
    o += std::string(1, (char)box::DH);
    o += " " + std::to_string(ed.curLine + 1) + ":" + std::to_string(ed.curVCol + 1) + " ";
    std::string p = ed.prefixHint();
    if (!p.empty()) o += std::string(1, (char)box::DH) + p;
    return o;
}

int EditWindow::key(const Event& e) {
    ed.highlightLine = -1;
    int r = ed.handleKey(e);
    switch (r) {
    case ED_NONE: return 0;
    case ED_HANDLED: return 1;
    case ED_SAVE: return cmSave;
    case ED_FIND: return cmFind;
    case ED_REPLACE: return cmReplace;
    case ED_SEARCH_AGAIN: return cmSearchAgain;
    case ED_READ_BLOCK: return cmReadBlock;
    case ED_WRITE_BLOCK: return cmWriteBlock;
    case ED_PRINT_BLOCK: return cmPrintBlock;
    case ED_GOTO_LINE: return cmGotoLine;
    }
    return 1;
}

void EditWindow::mouseContent(const Event& e, int lx, int ly, bool drag) {
    ed.highlightLine = -1;
    ed.mouse(e, lx, ly, drag);
}

bool EditWindow::vscroll(int* total, int* pos, int* page) {
    *total = ed.lineCount();
    *pos = ed.topLine;
    *page = ed.viewH;
    return true;
}
void EditWindow::setVScroll(int pos) {
    ed.topLine = std::max(0, std::min(pos, ed.lineCount() - 1));
}
bool EditWindow::hscroll(int* total, int* pos, int* page) {
    int m = 0;
    for (int i = 0; i < ed.lineCount(); i++) m = std::max(m, ed.vcolOf(i, (int)ed.lines[i].size()));
    *total = std::max(m + 1, ed.leftCol + ed.viewW);
    *pos = ed.leftCol;
    *page = ed.viewW;
    return true;
}
void EditWindow::setHScroll(int pos) { ed.leftCol = std::max(0, pos); }

// ---------------------------------------------------------------- message window
void MessageWindow::drawContent(Screen& s, const Rect& in, bool active) {
    viewH = in.h;
    if (sel >= (int)msgs.size()) sel = (int)msgs.size() - 1;
    if (sel < 0) sel = 0;
    for (int i = 0; i < in.h; i++) {
        int idx = top + i;
        if (idx >= (int)msgs.size()) break;
        const Message& m = msgs[idx];
        bool isSel = idx == sel;
        uint8_t a = isSel ? (active ? col::MsgSel : 0x3F) : col::MsgBack;
        if (isSel) s.fill(Rect(in.x, in.y + i, in.w, 1), ' ', a);
        std::string t = (m.kind == 3 ? std::string(1, (char)box::DOT) : std::string(" ")) + m.text;
        if (left < (int)t.size()) s.text(in.x, in.y + i, t.substr(left), a, in.w);
    }
    if (active && !msgs.empty() && sel - top >= 0 && sel - top < in.h) s.hideCursor();
}

void MessageWindow::select(int i, bool track) {
    if (msgs.empty()) return;
    sel = std::max(0, std::min(i, (int)msgs.size() - 1));
    if (sel < top) top = sel;
    if (sel >= top + viewH) top = sel - viewH + 1;
    if (track && !msgs[sel].file.empty()) g_app->gotoMessage(msgs[sel], false);
}

int MessageWindow::key(const Event& e) {
    if (e.mods & (M_CTRL | M_ALT)) return 0;
    switch (e.key) {
    case K_UP: select(sel - 1, true); return 1;
    case K_DOWN: select(sel + 1, true); return 1;
    case K_PGUP: select(sel - viewH, true); return 1;
    case K_PGDN: select(sel + viewH, true); return 1;
    case K_HOME: select(0, true); return 1;
    case K_END: select((int)msgs.size() - 1, true); return 1;
    case K_LEFT: if (left > 0) left--; return 1;
    case K_RIGHT: left++; return 1;
    case ' ': select(sel, true); return 1;
    case K_ENTER:
        if (sel < (int)msgs.size() && !msgs[sel].file.empty()) g_app->gotoMessage(msgs[sel], true);
        return 1;
    case K_DEL:
        if (sel < (int)msgs.size()) { msgs.erase(msgs.begin() + sel); select(sel, false); }
        return 1;
    }
    return 0;
}

void MessageWindow::mouseContent(const Event& e, int, int ly, bool drag) {
    if (e.wheel) { top = std::max(0, std::min(top + e.wheel, std::max(0, (int)msgs.size() - viewH))); return; }
    if (!(e.down || drag)) return;
    int idx = top + std::max(0, ly);
    if (idx < (int)msgs.size()) {
        select(idx, true);
        if (e.dbl && !msgs[sel].file.empty()) g_app->gotoMessage(msgs[sel], true);
    }
}

bool MessageWindow::vscroll(int* total, int* pos, int* page) { *total = (int)msgs.size(); *pos = top; *page = viewH; return true; }
bool MessageWindow::hscroll(int* total, int* pos, int* page) {
    int m = 0;
    for (auto& x : msgs) m = std::max(m, (int)x.text.size() + 1);
    *total = std::max(m, left + r.w - 2);
    *pos = left;
    *page = r.w - 2;
    return true;
}

// ---------------------------------------------------------------- help window
void HelpWindow::show(const std::string& t, bool push) {
    if (extOf(t) == ".h") {
        std::string p = joinPath(joinPath(g_app->home, "include"), t);
        if (exists(p)) {
            if (EditWindow* e = g_app->openFile(p)) e->ed.readOnly = true;
            return;
        }
    }
    if (push && !topic.empty()) history.push_back({topic, top});
    if (history.size() > 40) history.erase(history.begin());
    topic = t;
    lines.clear();
    links.clear();
    example.clear();
    top = 0;
    sel = -1;
    const auto& tp = helpTopics();
    std::string text;
    auto it = tp.find(t);
    if (it == tp.end()) {
        for (auto& kv : tp) if (toLowerStr(kv.first) == toLowerStr(t)) { it = tp.find(kv.first); break; }
    }
    if (it != tp.end()) text = it->second;
    else {
        std::string lib = g_app->lookupLibrary(t);
        text = lib.empty() ? "\n  No help is available for '" + t + "'.\n\n  See the {Index} or the {Contents}." : lib;
    }
    // split off an example
    size_t ex = text.find("\nEXAMPLE:\n");
    if (ex != std::string::npos) {
        example = text.substr(ex + 10);
        text = text.substr(0, ex) + "\n\n Example:\n" + example;
    }
    size_t st = 0;
    while (st <= text.size()) {
        size_t nl = text.find('\n', st);
        std::string raw = text.substr(st, nl == std::string::npos ? std::string::npos : nl - st);
        std::string out;
        int ln = (int)lines.size();
        for (size_t i = 0; i < raw.size(); i++) {
            if (raw[i] == '{') {
                size_t e = raw.find('}', i);
                if (e != std::string::npos) {
                    std::string body = raw.substr(i + 1, e - i - 1);
                    size_t colon = body.find(':');
                    std::string shown = colon == std::string::npos ? body : body.substr(0, colon);
                    std::string target = colon == std::string::npos ? body : body.substr(colon + 1);
                    links.push_back({ln, (int)out.size(), (int)shown.size(), target});
                    out += shown;
                    i = e;
                    continue;
                }
            }
            out += raw[i];
        }
        lines.push_back(out);
        if (nl == std::string::npos) break;
        st = nl + 1;
    }
    if (!links.empty()) sel = 0;
}

void HelpWindow::ensureSelVisible() {
    if (sel < 0 || sel >= (int)links.size()) return;
    int l = links[sel].line;
    if (l < top) top = l;
    if (l >= top + viewH) top = l - viewH + 1;
}

void HelpWindow::drawContent(Screen& s, const Rect& in, bool active) {
    viewH = in.h;
    for (int i = 0; i < in.h; i++) {
        int idx = top + i;
        if (idx >= (int)lines.size()) break;
        s.text(in.x + 1, in.y + i, lines[idx], col::HelpBack, in.w - 1);
    }
    for (int k = 0; k < (int)links.size(); k++) {
        const HelpLink& L = links[k];
        int row = L.line - top;
        if (row < 0 || row >= in.h) continue;
        uint8_t a = (k == sel && active) ? col::HelpLinkSel : col::HelpLink;
        for (int j = 0; j < L.len; j++) s.putAttr(in.x + 1 + L.start + j, in.y + row, a);
        if (k == sel && active) s.setCursor(in.x + 1 + L.start, in.y + row);
    }
}

int HelpWindow::key(const Event& e) {
    if (e.mods & (M_CTRL | M_ALT)) return 0;
    int n = (int)links.size();
    switch (e.key) {
    case K_TAB:
        if (n) { sel = (e.mods & M_SHIFT) ? (sel + n - 1) % n : (sel + 1) % n; ensureSelVisible(); }
        return 1;
    case K_ENTER:
        if (sel >= 0 && sel < n) show(links[sel].topic);
        return 1;
    case K_UP: if (top > 0) top--; return 1;
    case K_DOWN: if (top + viewH < (int)lines.size()) top++; return 1;
    case K_PGUP: top = std::max(0, top - viewH); return 1;
    case K_PGDN: top = std::max(0, std::min(top + viewH, (int)lines.size() - viewH)); return 1;
    case K_HOME: top = 0; return 1;
    case K_END: top = std::max(0, (int)lines.size() - viewH); return 1;
    case K_LEFT:
        if (n) { sel = (sel + n - 1) % n; ensureSelVisible(); }
        return 1;
    case K_RIGHT:
        if (n) { sel = (sel + 1) % n; ensureSelVisible(); }
        return 1;
    case K_ESC: return cmCloseWin;
    case K_BS: if (!history.empty()) { auto h = history.back(); history.pop_back(); show(h.first, false); top = h.second; } return 1;
    }
    if (e.key > 32 && e.key < 256 && n) {
        // jump to the next link starting with this letter
        for (int k = 1; k <= n; k++) {
            int i = (sel + k) % n;
            const std::string& ln = lines[links[i].line];
            if (toupper((unsigned char)ln[links[i].start]) == toupper(e.key)) { sel = i; ensureSelVisible(); break; }
        }
        return 1;
    }
    return 0;
}

void HelpWindow::mouseContent(const Event& e, int lx, int ly, bool) {
    if (e.wheel) { top = std::max(0, std::min(top + e.wheel, std::max(0, (int)lines.size() - viewH))); return; }
    if (!e.down) return;
    int line = top + ly, x = lx - 1;
    for (int k = 0; k < (int)links.size(); k++) {
        const HelpLink& L = links[k];
        if (L.line == line && x >= L.start && x < L.start + L.len) {
            sel = k;
            show(L.topic);
            return;
        }
    }
}

bool HelpWindow::vscroll(int* total, int* pos, int* page) { *total = (int)lines.size(); *pos = top; *page = viewH; return true; }

// ---------------------------------------------------------------- project window
std::string ProjectWindow::title() const {
    return "Project: " + fileName(g_app->prj.path);
}

void ProjectWindow::drawContent(Screen& s, const Rect& in, bool active) {
    viewH = in.h;
    auto& files = g_app->prj.files;
    if (sel >= (int)files.size()) sel = (int)files.size() - 1;
    if (sel < 0) sel = 0;
    s.text(in.x + 1, in.y, "File name", 0x3E);
    s.text(in.x + 20, in.y, "Location", 0x3E);
    s.text(in.x + std::max(30, in.w - 12), in.y, "Lines", 0x3E);
    for (int i = 0; i + 1 < in.h; i++) {
        int idx = top + i;
        if (idx >= (int)files.size()) break;
        std::string full = g_app->projectFilePath(idx);
        bool isSel = idx == sel;
        uint8_t a = isSel ? (active ? col::MsgSel : 0x3F) : col::MsgBack;
        if (isSel) s.fill(Rect(in.x, in.y + 1 + i, in.w, 1), ' ', a);
        s.text(in.x + 1, in.y + 1 + i, fileName(full), a, 18);
        std::string d = dirOf(full);
        s.text(in.x + 20, in.y + 1 + i, d, a, std::max(0, std::max(30, in.w - 12) - 21));
        long long sz = fileSize(full);
        s.text(in.x + std::max(30, in.w - 12), in.y + 1 + i, sz < 0 ? "n/a" : "", a);
        if (sz >= 0) {
            // count lines lazily (files are small)
            FILE* f = fopen(full.c_str(), "rb");
            int lines = 0;
            if (f) { int c; while ((c = fgetc(f)) != EOF) if (c == '\n') lines++; fclose(f); }
            s.text(in.x + std::max(30, in.w - 12), in.y + 1 + i, std::to_string(lines), a);
        }
    }
    if (files.empty()) s.text(in.x + 1, in.y + 1, "(empty - press Ins to add files)", col::MsgBack);
}

int ProjectWindow::key(const Event& e) {
    if (e.mods & (M_CTRL | M_ALT)) return 0;
    int n = (int)g_app->prj.files.size();
    switch (e.key) {
    case K_UP: if (sel > 0) sel--; break;
    case K_DOWN: if (sel + 1 < n) sel++; break;
    case K_HOME: sel = 0; break;
    case K_END: sel = std::max(0, n - 1); break;
    case K_PGUP: sel = std::max(0, sel - viewH); break;
    case K_PGDN: sel = std::max(0, std::min(n - 1, sel + viewH)); break;
    case K_INS: return cmAddItem;
    case K_DEL: return cmDelItem;
    case K_ENTER: if (sel < n) g_app->openFile(g_app->projectFilePath(sel)); return 1;
    default: return 0;
    }
    if (sel < top) top = sel;
    if (sel >= top + viewH - 1) top = sel - viewH + 2;
    return 1;
}

void ProjectWindow::mouseContent(const Event& e, int, int ly, bool) {
    if (!e.down) return;
    int idx = top + ly - 1;
    if (idx >= 0 && idx < (int)g_app->prj.files.size()) {
        sel = idx;
        if (e.dbl) g_app->openFile(g_app->projectFilePath(sel));
    }
}

bool ProjectWindow::vscroll(int* total, int* pos, int* page) { *total = (int)g_app->prj.files.size(); *pos = top; *page = viewH - 1; return true; }

} // namespace ide
