// editor.cpp - text buffer and editor view
#include "editor.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>
#include <unordered_set>

using namespace tui;

namespace ide {

EditorOptions g_edOpts;

bool isIdentChar(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

std::string wordAt(const std::string& line, int col) {
    if (col > (int)line.size()) col = (int)line.size();
    int a = col, b = col;
    if ((a >= (int)line.size() || !isIdentChar((unsigned char)line[a])) && a > 0 && isIdentChar((unsigned char)line[a - 1])) a--, b--;
    while (a > 0 && isIdentChar((unsigned char)line[a - 1])) a--;
    while (b < (int)line.size() && isIdentChar((unsigned char)line[b])) b++;
    return line.substr(a, b - a);
}

Editor::Editor() {
    for (auto& m : markers) m[0] = m[1] = -1;
}

// ---------------------------------------------------------------- file I/O
bool Editor::load(const std::string& path, std::string* err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) { if (err) *err = "Unable to open file " + path; return false; }
    std::stringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    crlf = s.find("\r\n") != std::string::npos || s.find('\n') == std::string::npos;
    ctrlZ = false;
    if (!s.empty() && s.back() == 0x1A) { s.pop_back(); ctrlZ = true; }
    setText(s);
    modified = false;
    undoStack.clear(); redoStack.clear();
    return true;
}

void Editor::setText(const std::string& s) {
    lines.clear();
    std::string cur;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '\n') {
            if (!cur.empty() && cur.back() == '\r') cur.pop_back();
            lines.push_back(cur);
            cur.clear();
        } else cur += c;
    }
    if (!cur.empty() && cur.back() == '\r') cur.pop_back();
    lines.push_back(cur);
    curLine = curVCol = topLine = leftCol = 0;
    hasSel = false;
    stateValid = 0;
}

std::string Editor::text() const {
    std::string o;
    for (size_t i = 0; i < lines.size(); i++) {
        if (i) o += crlf ? "\r\n" : "\n";
        o += lines[i];
    }
    return o;
}

bool Editor::save(const std::string& path, std::string* err) {
    if (g_edOpts.backupFiles) {
        std::ifstream test(path, std::ios::binary);
        if (test) {
            test.close();
            std::string bak = path;
            size_t dot = bak.find_last_of('.');
            size_t slash = bak.find_last_of("/\\");
            if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) bak = bak.substr(0, dot);
            bak += ".bak";
            std::remove(bak.c_str());
            std::rename(path.c_str(), bak.c_str());
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) { if (err) *err = "Unable to create file " + path; return false; }
    std::string t = text();
    if (ctrlZ) t += (char)0x1A;
    out.write(t.data(), t.size());
    if (!out) { if (err) *err = "Error writing " + path; return false; }
    modified = false;
    return true;
}

// ---------------------------------------------------------------- primitives
std::string Editor::getText(Pos a, Pos b) const {
    if (b < a) std::swap(a, b);
    if (a.line == b.line) return lines[a.line].substr(a.col, b.col - a.col);
    std::string o = lines[a.line].substr(a.col);
    for (int l = a.line + 1; l < b.line; l++) o += "\n" + lines[l];
    o += "\n" + lines[b.line].substr(0, b.col);
    return o;
}

Pos Editor::insert(Pos p, const std::string& s) {
    if (s.empty()) return p;
    std::string& ln = lines[p.line];
    if (p.col > (int)ln.size()) p.col = (int)ln.size();
    std::string after = ln.substr(p.col);
    ln.erase(p.col);
    Pos end = p;
    size_t start = 0;
    std::vector<std::string> extra;
    for (;;) {
        size_t nl = s.find('\n', start);
        std::string piece = s.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (start == 0) { lines[p.line] += piece; end.col = (int)lines[p.line].size(); }
        else { extra.push_back(piece); end.col = (int)piece.size(); }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    if (!extra.empty()) {
        lines.insert(lines.begin() + p.line + 1, extra.begin(), extra.end());
        end.line = p.line + (int)extra.size();
        // breakpoints follow their lines
        int n = (int)extra.size();
        std::set<int> moved;
        for (int b : bpLines) moved.insert((b > p.line || (b == p.line && p.col == 0)) ? b + n : b);
        bpLines = moved;
    }
    lines[end.line] += after;
    modified = true;
    invalidate(p.line);
    if (!replaying) {
        undoStack.push_back({true, p, end, s, curLine, curVCol, group});
        redoStack.clear();
    }
    return end;
}

std::string Editor::erase(Pos a, Pos b) {
    if (b < a) std::swap(a, b);
    if (a == b) return "";
    std::string t = getText(a, b);
    std::string tail = lines[b.line].substr(b.col);
    lines[a.line].erase(a.col);
    lines[a.line] += tail;
    if (b.line > a.line) {
        lines.erase(lines.begin() + a.line + 1, lines.begin() + b.line + 1);
        int n = b.line - a.line;
        std::set<int> moved;
        for (int bl : bpLines) {
            if (bl > b.line) moved.insert(bl - n);
            else if (bl <= a.line) moved.insert(bl);
        }
        bpLines = moved;
    }
    modified = true;
    invalidate(a.line);
    if (!replaying) {
        undoStack.push_back({false, a, b, t, curLine, curVCol, group});
        redoStack.clear();
    }
    return t;
}

bool Editor::undo() {
    if (undoStack.empty()) return false;
    int g = undoStack.back().group;
    replaying = true;
    int cl = curLine, cv = curVCol;
    while (!undoStack.empty() && undoStack.back().group == g) {
        UndoRec r = undoStack.back();
        undoStack.pop_back();
        if (r.ins) erase(r.a, r.b);
        else insert(r.a, r.text);
        cl = r.curLine; cv = r.curVCol;
        redoStack.push_back(r);
    }
    replaying = false;
    hasSel = false;
    curLine = std::min(cl, lineCount() - 1); curVCol = cv;
    lastWasTyping = false;
    group++;
    ensureVisible();
    return true;
}

bool Editor::redo() {
    if (redoStack.empty()) return false;
    int g = redoStack.back().group;
    replaying = true;
    Pos endp;
    while (!redoStack.empty() && redoStack.back().group == g) {
        UndoRec r = redoStack.back();
        redoStack.pop_back();
        if (r.ins) endp = insert(r.a, r.text);
        else { erase(r.a, r.b); endp = r.a; }
        undoStack.push_back(r);
    }
    replaying = false;
    hasSel = false;
    curLine = endp.line; curVCol = vcolOf(endp.line, endp.col);
    lastWasTyping = false;
    group++;
    ensureVisible();
    return true;
}

// ---------------------------------------------------------------- columns
int Editor::vcolOf(int line, int col) const {
    const std::string& s = lines[line];
    int v = 0;
    for (int i = 0; i < col && i < (int)s.size(); i++) {
        if (s[i] == '\t') v += g_edOpts.tabSize - v % g_edOpts.tabSize;
        else v++;
    }
    if (col > (int)s.size()) v += col - (int)s.size();
    return v;
}

int Editor::colOf(int line, int vcol, bool* inside) const {
    const std::string& s = lines[line];
    int v = 0;
    if (inside) *inside = false;
    for (int i = 0; i < (int)s.size(); i++) {
        int w = s[i] == '\t' ? g_edOpts.tabSize - v % g_edOpts.tabSize : 1;
        if (vcol < v + w) { if (inside) *inside = vcol != v; return i; }
        v += w;
    }
    return (int)s.size();
}

Pos Editor::cursorPos() const { return Pos(curLine, colOf(curLine, curVCol)); }

void Editor::setCursor(Pos p, bool select) {
    p.line = std::max(0, std::min(p.line, lineCount() - 1));
    p.col = std::max(0, std::min(p.col, (int)lines[p.line].size()));
    moveTo(p.line, vcolOf(p.line, p.col), select);
}
void Editor::setCursorV(int line, int vcol, bool select) { moveTo(line, vcol, select); }

Pos Editor::materialize() {
    std::string& s = lines[curLine];
    int endV = vcolOf(curLine, (int)s.size());
    if (curVCol > endV) {
        // pad with spaces up to the cursor
        Pos p(curLine, (int)s.size());
        return insert(p, std::string(curVCol - endV, ' '));
    }
    bool inside;
    int col = colOf(curLine, curVCol, &inside);
    if (inside && col < (int)s.size() && s[col] == '\t') {
        int v0 = vcolOf(curLine, col);
        int w = g_edOpts.tabSize - v0 % g_edOpts.tabSize;
        erase(Pos(curLine, col), Pos(curLine, col + 1));
        insert(Pos(curLine, col), std::string(w, ' '));
        return Pos(curLine, col + (curVCol - v0));
    }
    return Pos(curLine, col);
}

// ---------------------------------------------------------------- selection
bool Editor::selection(Pos* a, Pos* b) const {
    if (!hasSel) return false;
    Pos pa(selALine, colOf(selALine, selAVCol)), pb(selBLine, colOf(selBLine, selBVCol));
    if (pb < pa) std::swap(pa, pb);
    if (pa == pb) return false;
    *a = pa; *b = pb;
    return true;
}

std::string Editor::selectedText() const {
    Pos a, b;
    if (!selection(&a, &b)) return "";
    return getText(a, b);
}

void Editor::deleteSelection() {
    Pos a, b;
    if (!selection(&a, &b)) { hasSel = false; return; }
    erase(a, b);
    hasSel = false;
    curLine = a.line; curVCol = vcolOf(a.line, a.col);
    ensureVisible();
}

void Editor::selectAll() {
    hasSel = true;
    selALine = 0; selAVCol = 0;
    selBLine = lineCount() - 1; selBVCol = vcolOf(selBLine, (int)lines[selBLine].size());
    blockHidden = false;
}

void Editor::selectWord() {
    const std::string& s = lines[curLine];
    int c = colOf(curLine, curVCol);
    int a = c, b = c;
    if (a < (int)s.size() && isIdentChar((unsigned char)s[a])) {
        while (a > 0 && isIdentChar((unsigned char)s[a - 1])) a--;
        while (b < (int)s.size() && isIdentChar((unsigned char)s[b])) b++;
    } else if (a > 0 && isIdentChar((unsigned char)s[a - 1])) {
        while (a > 0 && isIdentChar((unsigned char)s[a - 1])) a--;
    } else return;
    hasSel = true; blockHidden = false; stickySel = false;
    selALine = selBLine = curLine;
    selAVCol = vcolOf(curLine, a); selBVCol = vcolOf(curLine, b);
    curVCol = selBVCol;
}

void Editor::selMoveBegin(bool select, int oldLine, int oldVCol) {
    if (select) {
        if (!hasSel || selBLine != oldLine || selBVCol != oldVCol) {
            selALine = oldLine; selAVCol = oldVCol;
        }
        hasSel = true; blockHidden = false; stickySel = false;
        selBLine = curLine; selBVCol = curVCol;
    } else if (!g_edOpts.persistentBlocks && !stickySel) hasSel = false;
}

// ---------------------------------------------------------------- movement
void Editor::moveTo(int line, int vcol, bool select) {
    int ol = curLine, ov = curVCol;
    curLine = std::max(0, std::min(line, lineCount() - 1));
    curVCol = std::max(0, std::min(vcol, 1023));
    selMoveBegin(select, ol, ov);
    lastWasTyping = false;
    ensureVisible();
}

void Editor::ensureVisible() {
    if (curLine < topLine) topLine = curLine;
    if (curLine >= topLine + viewH) topLine = curLine - viewH + 1;
    if (topLine < 0) topLine = 0;
    if (curVCol < leftCol) leftCol = curVCol;
    if (curVCol >= leftCol + viewW) leftCol = curVCol - viewW + 1;
    if (leftCol < 0) leftCol = 0;
}

void Editor::scrollTo(int top, int left) {
    topLine = std::max(0, std::min(top, lineCount() - 1));
    leftCol = std::max(0, left);
}

void Editor::wordLeft(bool sel) {
    Pos p = cursorPos();
    if (curVCol > vcolOf(curLine, (int)lines[curLine].size())) p.col = (int)lines[curLine].size();
    const std::string* s = &lines[p.line];
    if (p.col == 0) {
        if (p.line == 0) return;
        p.line--; p.col = (int)lines[p.line].size();
        setCursor(p, sel);
        return;
    }
    s = &lines[p.line];
    while (p.col > 0 && !isIdentChar((unsigned char)(*s)[p.col - 1])) p.col--;
    while (p.col > 0 && isIdentChar((unsigned char)(*s)[p.col - 1])) p.col--;
    setCursor(p, sel);
}

void Editor::wordRight(bool sel) {
    Pos p = cursorPos();
    const std::string& s = lines[p.line];
    if (p.col >= (int)s.size()) {
        if (p.line + 1 >= lineCount()) return;
        p.line++; p.col = 0;
        const std::string& n = lines[p.line];
        while (p.col < (int)n.size() && (n[p.col] == ' ' || n[p.col] == '\t')) p.col++;
        setCursor(p, sel);
        return;
    }
    if (isIdentChar((unsigned char)s[p.col])) while (p.col < (int)s.size() && isIdentChar((unsigned char)s[p.col])) p.col++;
    else p.col++;
    while (p.col < (int)s.size() && (s[p.col] == ' ' || s[p.col] == '\t')) p.col++;
    setCursor(p, sel);
}

bool Editor::matchBrace() {
    Pos p = cursorPos();
    const char* opens = "([{";
    const char* closes = ")]}";
    auto charAt = [&](Pos q) -> int { return q.col < (int)lines[q.line].size() ? (unsigned char)lines[q.line][q.col] : -1; };
    int c = charAt(p);
    if (c < 0 || !strchr("()[]{}", c)) {
        if (p.col > 0) { p.col--; c = charAt(p); }
        if (c < 0 || !strchr("()[]{}", c)) return false;
    }
    bool fwd = strchr(opens, c) != nullptr;
    int other = fwd ? closes[strchr(opens, c) - opens] : opens[strchr(closes, c) - closes];
    int depth = 0;
    Pos q = p;
    for (;;) {
        int ch = charAt(q);
        if (ch == c) depth++;
        else if (ch == other) { if (--depth == 0) { setCursor(q); return true; } }
        if (fwd) {
            q.col++;
            if (q.col > (int)lines[q.line].size()) { if (++q.line >= lineCount()) return false; q.col = 0; }
        } else {
            q.col--;
            if (q.col < 0) { if (--q.line < 0) return false; q.col = (int)lines[q.line].size(); }
        }
    }
}

// ---------------------------------------------------------------- editing
void Editor::typeChar(int ch) {
    if (readOnly) return;
    if (!lastWasTyping) newGroup();
    if (hasSel && !g_edOpts.persistentBlocks && !stickySel) deleteSelection();
    Pos p = materialize();
    if (!g_edOpts.insertMode && p.col < (int)lines[p.line].size()) erase(p, Pos(p.line, p.col + 1));
    insert(p, std::string(1, (char)ch));
    curVCol = vcolOf(p.line, p.col + 1);
    lastWasTyping = true;
    ensureVisible();
}

void Editor::newLine() {
    if (readOnly) return;
    if (hasSel && !g_edOpts.persistentBlocks && !stickySel) deleteSelection();
    std::string& s = lines[curLine];
    Pos p = cursorPos();
    bool inside;
    colOf(curLine, curVCol, &inside);
    if (inside) p = materialize();
    // indentation of the current line
    int ws = 0;
    while (ws < (int)s.size() && (s[ws] == ' ' || s[ws] == '\t')) ws++;
    int indentV = ws < (int)s.size() ? vcolOf(curLine, ws) : (ws == (int)s.size() && ws > 0 ? std::min(curVCol, vcolOf(curLine, ws)) : 0);
    if (!g_edOpts.autoIndent) indentV = 0;
    std::string rest = s.substr(std::min(p.col, (int)s.size()));
    if (!rest.empty() && indentV > 0) {
        // the moved text needs real indentation
        int lead = 0;
        while (lead < (int)rest.size() && (rest[lead] == ' ' || rest[lead] == '\t')) lead++;
        if (lead) erase(p, Pos(p.line, p.col + lead));
        std::string ind = s.substr(0, std::min(ws, p.col));
        if (vcolOf(curLine, (int)ind.size()) != indentV) ind = std::string(indentV, ' ');
        insert(Pos(p.line, std::min(p.col, (int)lines[p.line].size())), "\n" + ind);
    } else {
        insert(Pos(p.line, std::min(p.col, (int)s.size())), "\n");
        // remove trailing blanks left on the previous line when it is blank
        std::string& prev = lines[p.line];
        if (!prev.empty() && prev.find_first_not_of(" \t") == std::string::npos) erase(Pos(p.line, 0), Pos(p.line, (int)prev.size()));
    }
    curLine = p.line + 1;
    curVCol = indentV;
    hasSel = false;
    ensureVisible();
}

void Editor::backspace() {
    if (readOnly) return;
    if (hasSel && !g_edOpts.persistentBlocks && !stickySel) { Pos a, b; if (selection(&a, &b)) { deleteSelection(); return; } }
    int endV = vcolOf(curLine, (int)lines[curLine].size());
    {
        // backspace unindents: at the first non-blank character (or on a blank line)
        // move back to the previous indentation level
        const std::string& s = lines[curLine];
        int fnb = 0;
        while (fnb < (int)s.size() && (s[fnb] == ' ' || s[fnb] == '\t')) fnb++;
        bool blank = fnb == (int)s.size();
        int fnbV = vcolOf(curLine, fnb);
        if (g_edOpts.autoIndent && curVCol > 0 && (blank ? curVCol >= fnbV : curVCol == fnbV)) {
            int target = 0;
            for (int l = curLine - 1; l >= 0; l--) {
                const std::string& p = lines[l];
                int k = 0;
                while (k < (int)p.size() && (p[k] == ' ' || p[k] == '\t')) k++;
                if (k == (int)p.size()) continue;
                int v = vcolOf(l, k);
                if (v < curVCol) { target = v; break; }
            }
            if (blank) {
                if (fnb > 0) erase(Pos(curLine, 0), Pos(curLine, fnb));
            } else {
                erase(Pos(curLine, 0), Pos(curLine, fnb));
                if (target > 0) insert(Pos(curLine, 0), std::string(target, ' '));
            }
            curVCol = target;
            ensureVisible();
            return;
        }
    }
    if (curVCol > endV) { curVCol--; ensureVisible(); return; }
    if (curVCol == 0) {
        if (curLine == 0) return;
        int len = (int)lines[curLine - 1].size();
        erase(Pos(curLine - 1, len), Pos(curLine, 0));
        curLine--;
        curVCol = vcolOf(curLine, len);
        ensureVisible();
        return;
    }
    Pos p = materialize();
    if (p.col == 0) return;
    erase(Pos(p.line, p.col - 1), p);
    curVCol = vcolOf(p.line, p.col - 1);
    ensureVisible();
}

void Editor::delChar() {
    if (readOnly) return;
    if (hasSel && !g_edOpts.persistentBlocks && !stickySel) { Pos a, b; if (selection(&a, &b)) { deleteSelection(); return; } }
    int endV = vcolOf(curLine, (int)lines[curLine].size());
    if (curVCol >= endV) {
        if (curLine + 1 >= lineCount()) return;
        Pos p = materialize();
        erase(p, Pos(p.line + 1, 0));
        return;
    }
    Pos p = materialize();
    erase(p, Pos(p.line, p.col + 1));
}

void Editor::delLine() {
    if (readOnly) return;
    if (curLine + 1 < lineCount()) erase(Pos(curLine, 0), Pos(curLine + 1, 0));
    else erase(Pos(curLine, 0), Pos(curLine, (int)lines[curLine].size()));
    hasSel = false;
}

void Editor::delToEol() {
    if (readOnly) return;
    Pos p = cursorPos();
    erase(p, Pos(p.line, (int)lines[p.line].size()));
}

void Editor::delWordRight() {
    if (readOnly) return;
    Pos p = materialize();
    const std::string& s = lines[p.line];
    if (p.col >= (int)s.size()) { if (p.line + 1 < lineCount()) erase(p, Pos(p.line + 1, 0)); return; }
    int e = p.col;
    if (isIdentChar((unsigned char)s[e])) while (e < (int)s.size() && isIdentChar((unsigned char)s[e])) e++;
    else if (s[e] != ' ' && s[e] != '\t') e++;
    while (e < (int)s.size() && (s[e] == ' ' || s[e] == '\t')) e++;
    erase(p, Pos(p.line, e));
}

void Editor::tab() {
    if (readOnly) return;
    if (!g_edOpts.insertMode) {
        moveTo(curLine, (curVCol / g_edOpts.tabSize + 1) * g_edOpts.tabSize, false);
        return;
    }
    if (hasSel && !g_edOpts.persistentBlocks && !stickySel) deleteSelection();
    Pos p = materialize();
    if (g_edOpts.useTabChar) insert(p, "\t");
    else insert(p, std::string(g_edOpts.tabSize - curVCol % g_edOpts.tabSize, ' '));
    curVCol = (curVCol / g_edOpts.tabSize + 1) * g_edOpts.tabSize;
    ensureVisible();
}

void Editor::indentBlock(int dir) {
    if (readOnly) return;
    Pos a, b;
    if (!selection(&a, &b)) return;
    int last = b.line;
    if (b.col == 0 && b.line > a.line) last--;
    for (int l = a.line; l <= last; l++) {
        if (dir > 0) { if (!lines[l].empty()) insert(Pos(l, 0), " "); }
        else {
            if (lines[l].empty()) continue;
            if (lines[l][0] == ' ') erase(Pos(l, 0), Pos(l, 1));
            else if (lines[l][0] == '\t') {
                erase(Pos(l, 0), Pos(l, 1));
                insert(Pos(l, 0), std::string(g_edOpts.tabSize - 1, ' '));
            }
        }
    }
}

void Editor::paste(const std::string& s) {
    if (readOnly || s.empty()) return;
    newGroup();
    if (hasSel && !g_edOpts.persistentBlocks && !stickySel) deleteSelection();
    Pos p = materialize();
    Pos e = insert(p, s);
    hasSel = true; blockHidden = false;
    selALine = p.line; selAVCol = vcolOf(p.line, p.col);
    selBLine = e.line; selBVCol = vcolOf(e.line, e.col);
    curLine = e.line; curVCol = selBVCol;
    if (!g_edOpts.persistentBlocks) hasSel = false;
    ensureVisible();
}

// ---------------------------------------------------------------- search
static bool ciEq(char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); }

bool Editor::findInLine(const FindOptions& o, int line, int startCol, int endCol, bool backward, int* ma, int* mb) const {
    const std::string& s = lines[line];
    if (endCol > (int)s.size()) endCol = (int)s.size();
    if (startCol < 0) startCol = 0;
    if (startCol > endCol) return false;
    bool found = false;
    auto wordOk = [&](int a, int b) {
        if (!o.wholeWords) return true;
        if (a > 0 && isIdentChar((unsigned char)s[a - 1])) return false;
        if (b < (int)s.size() && isIdentChar((unsigned char)s[b])) return false;
        return true;
    };
    if (o.regex) {
        try {
            std::regex re(o.text, o.caseSensitive ? std::regex::ECMAScript : (std::regex::ECMAScript | std::regex::icase));
            std::string sub = s.substr(0, endCol);
            auto begin = std::sregex_iterator(sub.begin() + startCol, sub.end(), re,
                                              startCol > 0 ? std::regex_constants::match_prev_avail : std::regex_constants::match_default);
            for (auto it = begin; it != std::sregex_iterator(); ++it) {
                int a = startCol + (int)it->position(), b = a + (int)it->length();
                if (it->length() == 0) continue;
                if (!wordOk(a, b)) continue;
                *ma = a; *mb = b; found = true;
                if (!backward) break;
            }
        } catch (...) { return false; }
        return found;
    }
    int n = (int)o.text.size();
    if (n == 0) return false;
    for (int i = startCol; i + n <= endCol; i++) {
        bool ok = true;
        for (int k = 0; k < n && ok; k++) ok = o.caseSensitive ? s[i + k] == o.text[k] : ciEq(s[i + k], o.text[k]);
        if (ok && wordOk(i, i + n)) {
            *ma = i; *mb = i + n; found = true;
            if (!backward) break;
        }
    }
    return found;
}

bool Editor::find(const FindOptions& o, bool fromCursor, Pos* fa, Pos* fb) {
    Pos lo(0, 0), hi(lineCount() - 1, (int)lines.back().size());
    if (o.selectedOnly) { Pos a, b; if (selection(&a, &b)) { lo = a; hi = b; } }
    Pos start;
    if (fromCursor) start = cursorPos();
    else start = o.backward ? hi : lo;
    if (start < lo) start = lo;
    if (hi < start) start = hi;
    if (!o.backward) {
        for (int l = start.line; l <= hi.line; l++) {
            int sc = l == start.line ? start.col : 0;
            int ec = l == hi.line ? hi.col : (int)lines[l].size();
            int a, b;
            if (findInLine(o, l, sc, ec, false, &a, &b)) { *fa = Pos(l, a); *fb = Pos(l, b); return true; }
        }
    } else {
        for (int l = start.line; l >= lo.line; l--) {
            int sc = l == lo.line ? lo.col : 0;
            int ec = l == start.line ? start.col : (int)lines[l].size();
            int a, b;
            // a match must end at or before the cursor
            if (findInLine(o, l, sc, ec, true, &a, &b)) { *fa = Pos(l, a); *fb = Pos(l, b); return true; }
        }
    }
    return false;
}

// ---------------------------------------------------------------- keys
std::string Editor::prefixHint() const {
    if (prefix == 'K') return "^K";
    if (prefix == 'Q') return "^Q";
    if (prefix == 'P') return "^P";
    return "";
}

int Editor::handleKey(const Event& e) {
    int k = e.key, m = e.mods;
    bool shift = (m & M_SHIFT) != 0, ctrl = (m & M_CTRL) != 0, alt = (m & M_ALT) != 0;
    int sel = shift;
    int pageH = std::max(1, viewH - 1);

    if (prefix == 'P') {
        prefix = 0;
        int c = k;
        if (ctrl && k >= 'A' && k <= 'Z') c = k - 'A' + 1;
        else if (k == K_ENTER) c = 13; else if (k == K_ESC) c = 27; else if (k == K_TAB) c = 9; else if (k == K_BS) c = 8;
        if (c > 0 && c < 256) typeChar(c);
        return ED_HANDLED;
    }
    if (prefix == 'K' || prefix == 'Q') {
        int p = prefix;
        prefix = 0;
        int c = (k >= 'a' && k <= 'z') ? k - 32 : k;
        if (alt || k == K_ESC) return ED_HANDLED;
        newGroup();
        if (p == 'K') {
            Pos a, b;
            switch (c) {
            case 'B': stickySel = true; selALine = curLine; selAVCol = curVCol; if (!hasSel) { selBLine = curLine; selBVCol = curVCol; } hasSel = true; blockHidden = false; return ED_HANDLED;
            case 'K': stickySel = true; selBLine = curLine; selBVCol = curVCol; if (!hasSel) { selALine = curLine; selAVCol = curVCol; } hasSel = true; blockHidden = false; return ED_HANDLED;
            case 'T': selectWord(); stickySel = true; return ED_HANDLED;
            case 'L': hasSel = true; stickySel = true; blockHidden = false; selALine = curLine; selAVCol = 0;
                if (curLine + 1 < lineCount()) { selBLine = curLine + 1; selBVCol = 0; } else { selBLine = curLine; selBVCol = vcolOf(curLine, (int)lines[curLine].size()); }
                return ED_HANDLED;
            case 'H': blockHidden = !blockHidden; return ED_HANDLED;
            case 'Y': if (selection(&a, &b)) deleteSelection(); return ED_HANDLED;
            case 'C': {
                if (!selection(&a, &b) || readOnly) return ED_HANDLED;
                std::string t = getText(a, b);
                Pos p = materialize();
                Pos e2 = insert(p, t);
                selALine = p.line; selAVCol = vcolOf(p.line, p.col);
                selBLine = e2.line; selBVCol = vcolOf(e2.line, e2.col);
                hasSel = true; blockHidden = false; stickySel = true;
                return ED_HANDLED;
            }
            case 'V': {
                if (!selection(&a, &b) || readOnly) return ED_HANDLED;
                Pos p = materialize();
                if (a < p && p < b) return ED_HANDLED;
                std::string t = getText(a, b);
                erase(a, b);
                if (b <= p) {
                    if (p.line == b.line) p = Pos(a.line, a.col + (p.col - b.col));
                    else p.line -= b.line - a.line;
                }
                Pos e2 = insert(p, t);
                selALine = p.line; selAVCol = vcolOf(p.line, p.col);
                selBLine = e2.line; selBVCol = vcolOf(e2.line, e2.col);
                hasSel = true; blockHidden = false; stickySel = true;
                curLine = p.line; curVCol = selAVCol;
                ensureVisible();
                return ED_HANDLED;
            }
            case 'I': indentBlock(1); return ED_HANDLED;
            case 'U': indentBlock(-1); return ED_HANDLED;
            case 'R': return ED_READ_BLOCK;
            case 'W': return ED_WRITE_BLOCK;
            case 'S': return ED_SAVE;
            case 'P': return ED_PRINT_BLOCK;
            }
            if (c >= '0' && c <= '9') { markers[c - '0'][0] = curLine; markers[c - '0'][1] = curVCol; }
            return ED_HANDLED;
        } else {
            switch (c) {
            case 'F': return ED_FIND;
            case 'A': return ED_REPLACE;
            case 'Y': delToEol(); return ED_HANDLED;
            case 'R': moveTo(0, 0, false); return ED_HANDLED;
            case 'C': moveTo(lineCount() - 1, vcolOf(lineCount() - 1, (int)lines.back().size()), false); return ED_HANDLED;
            case 'S': moveTo(curLine, 0, false); return ED_HANDLED;
            case 'D': moveTo(curLine, vcolOf(curLine, (int)lines[curLine].size()), false); return ED_HANDLED;
            case 'E': moveTo(topLine, curVCol, false); return ED_HANDLED;
            case 'X': moveTo(std::min(lineCount() - 1, topLine + viewH - 1), curVCol, false); return ED_HANDLED;
            case 'B': if (hasSel) { bool keep = hasSel; moveTo(std::min(selALine, selBLine), selALine < selBLine ? selAVCol : selALine > selBLine ? selBVCol : std::min(selAVCol, selBVCol), false); hasSel = keep; } return ED_HANDLED;
            case 'K': if (hasSel) { bool keep = hasSel; moveTo(std::max(selALine, selBLine), selALine > selBLine ? selAVCol : selALine < selBLine ? selBVCol : std::max(selAVCol, selBVCol), false); hasSel = keep; } return ED_HANDLED;
            case '[': case ']': matchBrace(); return ED_HANDLED;
            }
            if (c >= '0' && c <= '9' && markers[c - '0'][0] >= 0) moveTo(markers[c - '0'][0], markers[c - '0'][1], false);
            return ED_HANDLED;
        }
    }

    // printable characters
    if (!ctrl && !alt && k >= 32 && k < 256) { typeChar(k); return ED_HANDLED; }
    if (k != K_LEFT && k != K_RIGHT && k != K_UP && k != K_DOWN) newGroup();

    if (ctrl && !alt) {
        switch (k) {
        case 'K': prefix = 'K'; return ED_HANDLED;
        case 'Q': prefix = 'Q'; return ED_HANDLED;
        case 'P': prefix = 'P'; return ED_HANDLED;
        case 'S': moveTo(curLine, curVCol - 1, false); return ED_HANDLED;
        case 'D': moveTo(curLine, curVCol + 1, false); return ED_HANDLED;
        case 'E': moveTo(curLine - 1, curVCol, false); return ED_HANDLED;
        case 'X': moveTo(curLine + 1, curVCol, false); return ED_HANDLED;
        case 'A': wordLeft(false); return ED_HANDLED;
        case 'F': wordRight(false); return ED_HANDLED;
        case 'R': topLine = std::max(0, topLine - pageH); moveTo(curLine - pageH, curVCol, false); return ED_HANDLED;
        case 'C': topLine = std::max(0, std::min(topLine + pageH, lineCount() - 1)); moveTo(curLine + pageH, curVCol, false); return ED_HANDLED;
        case 'W': if (topLine > 0) { topLine--; if (curLine >= topLine + viewH) moveTo(curLine - 1, curVCol, false); } return ED_HANDLED;
        case 'Z': if (topLine + 1 < lineCount()) { topLine++; if (curLine < topLine) moveTo(topLine, curVCol, false); } return ED_HANDLED;
        case 'Y': newGroup(); delLine(); return ED_HANDLED;
        case 'T': delWordRight(); return ED_HANDLED;
        case 'G': delChar(); return ED_HANDLED;
        case 'H': backspace(); return ED_HANDLED;
        case 'V': g_edOpts.insertMode = !g_edOpts.insertMode; return ED_HANDLED;
        case 'N': { if (readOnly) return ED_HANDLED; Pos p = cursorPos(); insert(p, "\n"); return ED_HANDLED; }
        case 'M': newLine(); return ED_HANDLED;
        case 'I': tab(); return ED_HANDLED;
        case 'L': return ED_SEARCH_AGAIN;
        case K_LEFT: wordLeft(sel); return ED_HANDLED;
        case K_RIGHT: wordRight(sel); return ED_HANDLED;
        case K_HOME: moveTo(topLine, curVCol, sel); return ED_HANDLED;
        case K_END: moveTo(std::min(lineCount() - 1, topLine + viewH - 1), curVCol, sel); return ED_HANDLED;
        case K_PGUP: moveTo(0, 0, sel); return ED_HANDLED;
        case K_PGDN: moveTo(lineCount() - 1, vcolOf(lineCount() - 1, (int)lines.back().size()), sel); return ED_HANDLED;
        case K_ENTER: return ED_HANDLED;
        }
    }
    if (ctrl && shift) {
        switch (k) {
        case K_LEFT: wordLeft(true); return ED_HANDLED;
        case K_RIGHT: wordRight(true); return ED_HANDLED;
        case K_HOME: moveTo(topLine, curVCol, true); return ED_HANDLED;
        case K_END: moveTo(std::min(lineCount() - 1, topLine + viewH - 1), curVCol, true); return ED_HANDLED;
        case K_PGUP: moveTo(0, 0, true); return ED_HANDLED;
        case K_PGDN: moveTo(lineCount() - 1, vcolOf(lineCount() - 1, (int)lines.back().size()), true); return ED_HANDLED;
        }
    }
    if (alt && k == K_BS) { if (shift) redo(); else undo(); return ED_HANDLED; }
    if (ctrl || alt) return ED_NONE;
    switch (k) {
    case K_LEFT: moveTo(curLine, curVCol - 1, sel); return ED_HANDLED;
    case K_RIGHT: moveTo(curLine, curVCol + 1, sel); return ED_HANDLED;
    case K_UP: moveTo(curLine - 1, curVCol, sel); return ED_HANDLED;
    case K_DOWN: moveTo(curLine + 1, curVCol, sel); return ED_HANDLED;
    case K_HOME: {
        // first press: start of text; second: column 1
        const std::string& s = lines[curLine];
        int ws = 0;
        while (ws < (int)s.size() && (s[ws] == ' ' || s[ws] == '\t')) ws++;
        int v = vcolOf(curLine, ws);
        moveTo(curLine, curVCol == v || ws == (int)s.size() ? 0 : (curVCol == 0 ? v : 0), sel);
        return ED_HANDLED;
    }
    case K_END: moveTo(curLine, vcolOf(curLine, (int)lines[curLine].size()), sel); return ED_HANDLED;
    case K_PGUP: topLine = std::max(0, topLine - pageH); moveTo(curLine - pageH, curVCol, sel); return ED_HANDLED;
    case K_PGDN: topLine = std::max(0, std::min(topLine + pageH, lineCount() - 1)); moveTo(curLine + pageH, curVCol, sel); return ED_HANDLED;
    case K_ENTER: if (!readOnly) newLine(); return ED_HANDLED;
    case K_BS: backspace(); return ED_HANDLED;
    case K_DEL: if (!shift) delChar(); return shift ? ED_NONE : ED_HANDLED;
    case K_INS: if (!shift) { g_edOpts.insertMode = !g_edOpts.insertMode; return ED_HANDLED; } return ED_NONE;
    case K_TAB: if (!shift) tab(); return ED_HANDLED;
    }
    return ED_NONE;
}

void Editor::mouse(const Event& e, int lx, int ly, bool drag) {
    int line = std::max(0, std::min(topLine + ly, lineCount() - 1));
    int vcol = std::max(0, leftCol + lx);
    newGroup();
    if (e.wheel) {
        topLine = std::max(0, std::min(topLine + e.wheel, lineCount() - 1));
        return;
    }
    if (e.down && e.dbl) {
        curLine = line; curVCol = vcol;
        selectWord();
        return;
    }
    if (e.down) {
        bool shift = (e.mods & M_SHIFT) != 0;
        if (shift) { moveTo(line, vcol, true); return; }
        hasSel = false;
        curLine = line; curVCol = vcol;
        selALine = line; selAVCol = vcol;
        ensureVisible();
        return;
    }
    if (drag) {
        // auto-scroll when dragging outside
        if (ly < 0 && topLine > 0) topLine--;
        if (ly >= viewH && topLine + viewH < lineCount()) topLine++;
        line = std::max(0, std::min(topLine + std::max(0, std::min(ly, viewH - 1)), lineCount() - 1));
        curLine = line; curVCol = vcol;
        selBLine = line; selBVCol = vcol;
        hasSel = true; blockHidden = false; stickySel = false;
        ensureVisible();
    }
}

// ---------------------------------------------------------------- syntax colouring
static const std::unordered_set<std::string>& keywords() {
    static const std::unordered_set<std::string> kw = {
        "auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else", "enum", "extern", "float",
        "for", "goto", "if", "int", "long", "register", "return", "short", "signed", "sizeof", "static", "struct", "switch",
        "typedef", "union", "unsigned", "void", "volatile", "while", "asm", "_asm", "__asm", "cdecl", "_cdecl", "__cdecl",
        "pascal", "_pascal", "__pascal", "far", "_far", "__far", "near", "_near", "__near", "huge", "_huge", "__huge",
        "interrupt", "_interrupt", "__interrupt", "_export", "_loadds", "_saveregs", "_seg", "_cs", "_ds", "_es", "_ss",
        "fortran", "_fastcall", "class", "delete", "friend", "inline", "new", "operator", "private", "protected", "public",
        "template", "this", "virtual", "throw", "try", "catch", "bool", "true", "false", "namespace", "using", "typename",
        "mutable", "explicit", "const_cast", "static_cast", "dynamic_cast", "reinterpret_cast", "typeid", "wchar_t"};
    return kw;
}

// state bits: 1 = inside /* */, 2 = preprocessor line continues
static int scanLine(const std::string& s, int st, std::vector<uint8_t>* cls) {
    if (cls) cls->assign(s.size(), S_TEXT);
    size_t i = 0, n = s.size();
    bool pp = (st & 2) != 0;
    bool comment = (st & 1) != 0;
    if (!pp && !comment) {
        size_t f = s.find_first_not_of(" \t");
        if (f != std::string::npos && s[f] == '#') pp = true;
    }
    auto mark = [&](size_t a, size_t b, uint8_t c) { if (cls) for (size_t k = a; k < b && k < n; k++) (*cls)[k] = c; };
    while (i < n) {
        if (comment) {
            size_t e = s.find("*/", i);
            if (e == std::string::npos) { mark(i, n, S_COMMENT); i = n; break; }
            mark(i, e + 2, S_COMMENT);
            i = e + 2;
            comment = false;
            continue;
        }
        char c = s[i];
        if (c == '/' && i + 1 < n && s[i + 1] == '*') { comment = true; mark(i, i + 2, S_COMMENT); i += 2; continue; }
        if (c == '/' && i + 1 < n && s[i + 1] == '/') { mark(i, n, S_COMMENT); i = n; break; }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < n && s[j] != c) { if (s[j] == '\\') j++; j++; }
            if (j < n) j++;
            mark(i, j, pp ? S_PREPROC : S_STRING);
            if (pp && cls && j <= n) {
                // #include "file" keeps the string colour
                mark(i, j, S_STRING);
            }
            i = j;
            continue;
        }
        if (pp) { mark(i, i + 1, S_PREPROC); i++; continue; }
        if (isIdentChar((unsigned char)c) && !(c >= '0' && c <= '9')) {
            size_t j = i;
            while (j < n && isIdentChar((unsigned char)s[j])) j++;
            if (keywords().count(s.substr(i, j - i))) mark(i, j, S_KEYWORD);
            i = j;
            continue;
        }
        if ((c >= '0' && c <= '9') || (c == '.' && i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '9')) {
            size_t j = i;
            while (j < n && (isIdentChar((unsigned char)s[j]) || s[j] == '.' ||
                             ((s[j] == '+' || s[j] == '-') && j > i && (s[j - 1] == 'e' || s[j - 1] == 'E') && !(s[i] == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X')))))
                j++;
            mark(i, j, S_NUMBER);
            i = j;
            continue;
        }
        if (c == ' ' || c == '\t') { i++; continue; }
        if (c == '@' || c == '`' || (unsigned char)c >= 0x80) { mark(i, i + 1, S_ILLEGAL); i++; continue; }
        mark(i, i + 1, S_SYMBOL);
        i++;
    }
    int out = comment ? 1 : 0;
    if (pp && !s.empty() && s.back() == '\\') out |= 2;
    return out;
}

// assembler: ; comments, '' and "" strings, instructions / directives / registers as keywords
static const std::unordered_set<std::string>& asmWords() {
    static std::unordered_set<std::string> w;
    if (w.empty()) {
        const char* list =
            "aaa aad aam aas adc add and bound call cbw clc cld cli cmc cmp cmps cmpsb cmpsw cwd daa das dec div enter esc "
            "hlt idiv imul in inc ins insb insw int into iret ja jae jb jbe jc jcxz je jg jge jl jle jmp jna jnae jnb jnbe "
            "jnc jne jng jnge jnl jnle jno jnp jns jnz jo jp jpe jpo js jz lahf lds lea leave les lock lods lodsb lodsw loop "
            "loope loopne loopnz loopz mov movs movsb movsw mul neg nop not or out outs outsb outsw pop popa popf push pusha "
            "pushf rcl rcr rep repe repne repnz repz ret retf retn rol ror sahf sal sar sbb scas scasb scasw shl shr stc std "
            "sti stos stosb stosw sub test wait xchg xlat xlatb xor arpl clts lar lgdt lidt lldt lmsw lsl ltr sgdt sidt sldt "
            "smsw str verr verw f2xm1 fabs fadd faddp fbld fbstp fchs fclex fcom fcomp fcompp fdecstp fdisi fdiv fdivp fdivr "
            "fdivrp feni ffree fiadd ficom ficomp fidiv fidivr fild fimul fincstp finit fist fistp fisub fisubr fld fld1 fldcw "
            "fldenv fldl2e fldl2t fldlg2 fldln2 fldpi fldz fmul fmulp fnclex fndisi fneni fninit fnop fnsave fnstcw fnstenv "
            "fnstsw fpatan fprem fptan frndint frstor fsave fscale fsetpm fsqrt fst fstcw fstenv fstp fstsw fsub fsubp fsubr "
            "fsubrp ftst fwait fxam fxch fxtract fyl2x fyl2xp1 "
            "ax bx cx dx si di bp sp al ah bl bh cl ch dl dh cs ds es ss st "
            "db dw dd df dq dt byte word dword fword qword tbyte near far ptr offset seg short type size length this "
            "equ proc endp segment ends assume group public extrn extern global end org even align label macro endm local "
            "rept irp irpc for forc while exitm if ife ifdef ifndef ifb ifnb ifidn ifidni ifdif ifdifi if1 if2 else elseif "
            "endif include includelib struc struct union record comm name title subttl page model dosseg arg uses jumps "
            "locals ideal masm comment .model .code .data .data? .const .stack .fardata .fardata? .startup .exit .8086 .186 "
            ".286 .286p .8087 .287 .radix codeseg dataseg udataseg startupcode exitcode mod shl shr and or xor not eq ne lt "
            "le gt ge high low dup ? $";
        std::string cur;
        for (const char* p = list;; p++) {
            if (*p == ' ' || !*p) { if (!cur.empty()) w.insert(cur); cur.clear(); if (!*p) break; }
            else cur += *p;
        }
    }
    return w;
}

static void scanAsmLine(const std::string& s, std::vector<uint8_t>& cls) {
    cls.assign(s.size(), S_TEXT);
    size_t i = 0, n = s.size();
    auto mark = [&](size_t a, size_t b, uint8_t c) { for (size_t k = a; k < b && k < n; k++) cls[k] = c; };
    auto idc = [](char c) { return isIdentChar((unsigned char)c) || c == '@' || c == '$' || c == '?' || c == '.'; };
    while (i < n) {
        char c = s[i];
        if (c == ';') { mark(i, n, S_COMMENT); break; }
        if (c == '\'' || c == '"') {
            size_t j = s.find(c, i + 1);
            j = j == std::string::npos ? n : j + 1;
            mark(i, j, S_STRING);
            i = j;
            continue;
        }
        if (c >= '0' && c <= '9') {
            size_t j = i;
            while (j < n && (isIdentChar((unsigned char)s[j]) || s[j] == '.')) j++;
            mark(i, j, S_NUMBER);
            i = j;
            continue;
        }
        if (idc(c)) {
            size_t j = i;
            while (j < n && idc(s[j])) j++;
            std::string w = s.substr(i, j - i);
            for (auto& ch : w) ch = (char)tolower((unsigned char)ch);
            if (asmWords().count(w)) mark(i, j, S_KEYWORD);
            i = j;
            continue;
        }
        if (c == ' ' || c == '\t') { i++; continue; }
        mark(i, i + 1, S_SYMBOL);
        i++;
    }
}

int Editor::stateAt(int line) {
    if ((int)lineState.size() < lineCount() + 1) lineState.resize(lineCount() + 1, 0);
    if (stateValid < 1) { lineState[0] = 0; stateValid = 1; }
    if (stateValid > lineCount()) stateValid = lineCount();
    while (stateValid <= line) {
        lineState[stateValid] = (uint8_t)scanLine(lines[stateValid - 1], lineState[stateValid - 1], nullptr);
        stateValid++;
    }
    return lineState[line];
}

void Editor::syntaxLine(int line, std::vector<uint8_t>& cls) {
    if (asmSyntax) { scanAsmLine(lines[line], cls); return; }
    int st = stateAt(line);
    scanLine(lines[line], st, &cls);
}

void Editor::draw(Screen& s, const Rect& r, bool active) {
    viewW = std::max(1, r.w);
    viewH = std::max(1, r.h);
    static const uint8_t synAttr[] = {0x1E, 0x1F, 0x17, 0x1B, 0x1B, 0x1A, 0x1E, 0x1C};
    Pos sa, sb;
    bool sel = !blockHidden && selection(&sa, &sb);
    std::vector<uint8_t> cls;
    bool hl = highlight && g_edOpts.syntaxHighlight;
    // keep the highlight state cache consistent with the line count
    if ((int)lineState.size() < lineCount() + 1) lineState.resize(lineCount() + 1, 0);
    for (int row = 0; row < r.h; row++) {
        int line = topLine + row;
        uint8_t base = 0x1E;
        if (line >= lineCount()) { s.fill(Rect(r.x, r.y + row, r.w, 1), ' ', base); continue; }
        const std::string& t = lines[line];
        if (hl) syntaxLine(line, cls); else cls.assign(t.size(), S_TEXT);
        bool track = line == highlightLine || line == execLine;
        bool bp = bpLines.count(line) && line != execLine;
        int v = 0;
        int x0 = r.x - leftCol;
        auto selAt = [&](int col) {
            if (!sel) return false;
            Pos p(line, col);
            return sa <= p && p < sb;
        };
        for (int i = 0; i < (int)t.size(); i++) {
            unsigned char c = (unsigned char)t[i];
            uint8_t a = track ? 0x3F : bp ? 0x4F : synAttr[cls[i]];
            if (selAt(i)) a = 0x71;
            if (c == '\t') {
                int w = g_edOpts.tabSize - v % g_edOpts.tabSize;
                for (int k = 0; k < w; k++) if (v + k >= leftCol && v + k < leftCol + r.w) s.put(x0 + v + k, r.y + row, ' ', a);
                v += w;
            } else {
                if (v >= leftCol && v < leftCol + r.w) s.put(x0 + v, r.y + row, c ? c : ' ', a);
                v++;
            }
        }
        // rest of the line; a selection that runs past the end of the line shows the line break
        bool selEol = sel && Pos(line, (int)t.size()) < sb && sa <= Pos(line, (int)t.size());
        for (int vv = std::max(v, leftCol); vv < leftCol + r.w; vv++) {
            uint8_t a = track ? 0x3F : bp ? 0x4F : base;
            if (selEol && vv == v) a = 0x71;
            s.put(x0 + vv, r.y + row, ' ', a);
        }
    }
    if (active) {
        int cx = curVCol - leftCol, cy = curLine - topLine;
        if (cx >= 0 && cx < r.w && cy >= 0 && cy < r.h) s.setCursor(r.x + cx, r.y + cy, !g_edOpts.insertMode);
    }
}

} // namespace ide
