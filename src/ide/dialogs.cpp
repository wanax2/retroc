// dialogs.cpp - file, search and options dialogs; help lookup
#include "ide.h"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace ide {

// ---------------------------------------------------------------- file dialog
static std::string fmtTime(long long t) {
    if (t < 0) return "";
    time_t tt = (time_t)t;
    struct tm* tm = localtime(&tt);
    if (!tm) return "";
    static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char buf[64];
    int h = tm->tm_hour % 12;
    snprintf(buf, sizeof buf, "%s %2d, %d  %2d:%02d%s", mon[tm->tm_mon], tm->tm_mday, tm->tm_year + 1900, h ? h : 12, tm->tm_min, tm->tm_hour < 12 ? "am" : "pm");
    return buf;
}

std::string App::fileDialog(const std::string& title, const std::string& mask0, bool forSave, int* cmdOut) {
    std::string dir = currentDir();
    std::string mask = mask0;
    const int W = 58, H = 19;
    Dialog d(W, H, title);
    InputLine* name = d.add(new InputLine(Rect(3, 3, 37, 1), forSave ? "" : mask));
    name->history = &set.openHistory;
    d.add(new Label(2, 2, "~N~ame", name));
    ListBox* lb = d.add(new ListBox(Rect(3, 6, 40, 9)));
    d.add(new Label(2, 5, "~F~iles", lb));
    d.add(new Button(45, 3, 11, forSave ? "O~K~" : "~O~pen", cmOK, true));
    if (!forSave) d.add(new Button(45, 6, 11, "~R~eplace", cmReplaceFile));
    d.add(new Button(45, forSave ? 6 : 9, 11, "Cancel", cmCancel));
    d.add(new Button(45, forSave ? 9 : 12, 11, "Help", cmHelp));
    StaticText* info1 = d.add(new StaticText(Rect(2, 16, W - 4, 1), ""));
    StaticText* info2 = d.add(new StaticText(Rect(2, 17, W - 4, 1), ""));
    info1->attr = info2->attr = 0x30;
    std::vector<bool> isDirItem;
    std::string sepStr(1, kSep);

    auto refresh = [&]() {
        lb->items.clear();
        isDirItem.clear();
        std::vector<std::string> dirs, files;
        std::error_code ec;
        for (auto& e : fs::directory_iterator(fs::u8path(dir), fs::directory_options::skip_permission_denied, ec)) {
            std::string n = e.path().filename().u8string();
            if (n.empty() || n[0] == '.') continue;
            std::error_code ec2;
            if (e.is_directory(ec2)) dirs.push_back(n);
            else if (wildMatch(mask, n)) files.push_back(n);
        }
        auto ci = [](const std::string& a, const std::string& b) { return toLowerStr(a) < toLowerStr(b); };
        std::sort(dirs.begin(), dirs.end(), ci);
        std::sort(files.begin(), files.end(), ci);
        for (auto& f : files) { lb->items.push_back(f); isDirItem.push_back(false); }
        fs::path p = fs::u8path(dir);
        if (p.has_parent_path() && p.parent_path() != p) { lb->items.push_back(".." + sepStr); isDirItem.push_back(true); }
        for (auto& dd : dirs) { lb->items.push_back(dd + sepStr); isDirItem.push_back(true); }
        lb->sel = 0;
        lb->top = 0;
        info1->text = joinPath(dir, mask);
        info2->text = "";
    };
    lb->onChange = [&]() {
        if (lb->sel < 0 || lb->sel >= (int)lb->items.size()) return;
        const std::string& it = lb->items[lb->sel];
        if (!isDirItem[lb->sel]) {
            name->set(it);
            std::string p = joinPath(dir, it);
            char buf[64];
            snprintf(buf, sizeof buf, "%10lld  ", fileSize(p));
            info2->text = it + std::string(std::max(1, 14 - (int)it.size()), ' ') + buf + fmtTime(fileTime(p));
        } else {
            info2->text = it + "   <DIR>";
        }
    };
    auto enterDir = [&](const std::string& item) {
        std::string n = item.substr(0, item.size() - 1);
        if (n == "..") dir = absPath(joinPath(dir, ".."));
        else dir = absPath(joinPath(dir, n));
        refresh();
        if (!forSave) name->set(mask);
    };
    std::string result;
    auto accept = [&](std::string input) -> bool {
        input = trim(input);
        if (input.empty()) return false;
        bool abs = input[0] == '/' || input[0] == '\\' || (input.size() > 1 && input[1] == ':');
        std::string path = abs ? input : joinPath(dir, input);
        if (input.find_first_of("*?") != std::string::npos) {
            std::string dpart = dirOf(path), mpart = fileName(path);
            if (isDir(dpart)) dir = absPath(dpart);
            mask = mpart;
            refresh();
            name->set(mask);
            return false;
        }
        if (isDir(path)) { dir = absPath(path); refresh(); name->set(forSave ? "" : mask); return false; }
        if (!forSave && !exists(path) && extOf(path).empty()) {
            for (const char* e : {".cpp", ".c", ".h", ".prj"}) if (exists(path + e)) { path += e; break; }
        }
        if (!exists(dirOf(absPath(path)))) { messageBox("\x03Invalid drive or directory", mbOK, "Error"); return false; }
        result = absPath(path);
        if (!forSave && !mask0.empty()) {
            auto& h = set.openHistory;
            h.erase(std::remove(h.begin(), h.end(), input), h.end());
            h.push_back(input);
            if (h.size() > 20) h.erase(h.begin());
        }
        return true;
    };
    lb->onActivate = [&]() {
        if (lb->sel < 0 || lb->sel >= (int)lb->items.size()) return;
        if (isDirItem[lb->sel]) enterDir(lb->items[lb->sel]);
        else d.press(cmOK);
    };
    d.onCommand = [&](Dialog& dd, int c) {
        if (c == cmHelp) { showHelp("File dialog"); return true; }
        if (c == cmOK || c == cmReplaceFile) {
            if (dd.focused() == lb && lb->sel >= 0 && lb->sel < (int)lb->items.size() && isDirItem[lb->sel]) { enterDir(lb->items[lb->sel]); return true; }
            return !accept(name->value);
        }
        return false;
    };
    refresh();
    if (!forSave) name->set(mask);
    d.setFocus(name);
    int r = d.run();
    if (cmdOut) *cmdOut = r;
    if (r != cmOK && r != cmReplaceFile) return "";
    return result;
}

// ---------------------------------------------------------------- search
bool App::findDialog(bool replace) {
    int W = 60, H = replace ? 18 : 16;
    Dialog d(W, H, replace ? "Replace Text" : "Find Text");
    EditWindow* ew = activeEditor();
    std::string initial = find.text;
    if (ew) {
        std::string sel = ew->ed.selectedText();
        if (!sel.empty() && sel.find('\n') == std::string::npos) initial = sel;
        else {
            std::string w = wordAt(ew->ed.lines[ew->ed.curLine], ew->ed.colOf(ew->ed.curLine, ew->ed.curVCol));
            if (!w.empty()) initial = w;
        }
    }
    InputLine* text = d.add(new InputLine(Rect(16, 2, 38, 1), initial));
    text->history = &set.findHistory;
    d.add(new Label(2, 2, "~T~ext to find", text));
    InputLine* repl = nullptr;
    int y = 4;
    if (replace) {
        repl = d.add(new InputLine(Rect(16, 4, 38, 1), find.replaceWith));
        repl->history = &set.replaceHistory;
        d.add(new Label(2, 4, "~N~ew text", repl));
        y = 6;
    }
    Cluster* opts = d.add(new Cluster(Rect(3, y + 1, 26, replace ? 4 : 3),
                                      replace ? std::vector<std::string>{"~C~ase sensitive", "~W~hole words only", "~R~egular expression", "~P~rompt on replace"}
                                              : std::vector<std::string>{"~C~ase sensitive", "~W~hole words only", "~R~egular expression"},
                                      false));
    d.add(new Label(2, y, "Options", opts));
    opts->setChecked(0, find.caseSensitive);
    opts->setChecked(1, find.wholeWords);
    opts->setChecked(2, find.regex);
    if (replace) opts->setChecked(3, find.promptReplace);
    Cluster* dirc = d.add(new Cluster(Rect(32, y + 1, 24, 2), {"Forwar~d~", "~B~ackward"}, true));
    d.add(new Label(31, y, "Direction", dirc));
    dirc->value = find.backward ? 1 : 0;
    int y2 = y + (replace ? 6 : 5);
    Cluster* scope = d.add(new Cluster(Rect(3, y2, 26, 2), {"~G~lobal", "~S~elected text"}, true));
    d.add(new Label(2, y2 - 1, "Scope", scope));
    scope->value = find.selectedOnly ? 1 : 0;
    Cluster* origin = d.add(new Cluster(Rect(32, y2, 24, 2), {"~F~rom cursor", "~E~ntire scope"}, true));
    d.add(new Label(31, y2 - 1, "Origin", origin));
    origin->value = find.entireScope ? 1 : 0;
    int by = H - 3;
    if (replace) {
        d.add(new Button(6, by, 10, "O~K~", cmOK, true));
        d.add(new Button(18, by, 14, "Change ~a~ll", cmUser + 1));
        d.add(new Button(34, by, 10, "Cancel", cmCancel));
        d.add(new Button(46, by, 10, "Help", cmHelp));
    } else {
        d.add(new Button(10, by, 10, "O~K~", cmOK, true));
        d.add(new Button(24, by, 10, "Cancel", cmCancel));
        d.add(new Button(38, by, 10, "Help", cmHelp));
    }
    d.onCommand = [&](Dialog&, int c) {
        if (c == cmHelp) { showHelp("Search"); return true; }
        return false;
    };
    d.setFocus(text);
    int r = d.run();
    if (r != cmOK && r != cmUser + 1) return false;
    if (text->value.empty()) return false;
    find.text = text->value;
    find.caseSensitive = opts->checked(0);
    find.wholeWords = opts->checked(1);
    find.regex = opts->checked(2);
    find.backward = dirc->value == 1;
    find.selectedOnly = scope->value == 1;
    find.entireScope = origin->value == 1;
    if (replace) {
        find.replaceWith = repl->value;
        find.promptReplace = opts->checked(3);
        find.replaceAll = r == cmUser + 1;
        auto& h = set.replaceHistory;
        h.erase(std::remove(h.begin(), h.end(), repl->value), h.end());
        h.push_back(repl->value);
    } else {
        find.replaceWith.clear();
        find.replaceAll = false;
    }
    auto& h = set.findHistory;
    h.erase(std::remove(h.begin(), h.end(), find.text), h.end());
    h.push_back(find.text);
    if (h.size() > 20) h.erase(h.begin());
    findValid = true;
    return true;
}

void App::doFind(bool again) {
    EditWindow* ew = activeEditor();
    if (!ew || !findValid) return;
    Editor& ed = ew->ed;
    bool fromCursor = again || !find.entireScope;
    Pos a, b;
    FindOptions o = find;
    if (again) o.selectedOnly = false;
    if (fromCursor && find.backward) {
        // start before the current match
        Pos sa, sb;
        if (ed.selection(&sa, &sb)) ed.setCursor(sa);
    }
    if (!ed.find(o, fromCursor, &a, &b)) {
        messageBox("\x03Search string not found.", mbOK, "Information");
        return;
    }
    ed.hasSel = true;
    ed.blockHidden = false;
    ed.stickySel = false;
    ed.selALine = a.line; ed.selAVCol = ed.vcolOf(a.line, a.col);
    ed.selBLine = b.line; ed.selBVCol = ed.vcolOf(b.line, b.col);
    if (find.backward) { ed.curLine = a.line; ed.curVCol = ed.selAVCol; }
    else { ed.curLine = b.line; ed.curVCol = ed.selBVCol; }
    ed.ensureVisible();
    if (ed.curLine - ed.topLine < 2 || ed.curLine - ed.topLine > ed.viewH - 2) ed.topLine = std::max(0, ed.curLine - ed.viewH / 2);
}

void App::doReplace() {
    EditWindow* ew = activeEditor();
    if (!ew || !findValid || ew->ed.readOnly) return;
    Editor& ed = ew->ed;
    ed.newGroup();
    FindOptions o = find;
    bool fromCursor = !find.entireScope;
    int count = 0;
    bool all = find.replaceAll;
    // selected-text scope is fixed at the start
    Pos lo, hi;
    bool scoped = o.selectedOnly && ed.selection(&lo, &hi);
    if (!fromCursor) ed.setCursor(o.backward ? Pos(ed.lineCount() - 1, (int)ed.lines.back().size()) : (scoped ? lo : Pos(0, 0)));
    else if (scoped) ed.setCursor(lo);
    for (;;) {
        Pos a, b;
        o.selectedOnly = false;
        if (!ed.find(o, true, &a, &b)) break;
        if (scoped && (a < lo || hi < b)) break;
        ed.hasSel = true; ed.blockHidden = false; ed.stickySel = false;
        ed.selALine = a.line; ed.selAVCol = ed.vcolOf(a.line, a.col);
        ed.selBLine = b.line; ed.selBVCol = ed.vcolOf(b.line, b.col);
        ed.curLine = b.line; ed.curVCol = ed.selBVCol;
        ed.ensureVisible();
        int ans = cmYes;
        if (find.promptReplace) {
            ans = messageBox("\x03Replace this occurrence?", mbYesNoCancel, "Confirm");
            if (ans == cmCancel) break;
        }
        std::string rep = find.replaceWith;
        if (find.regex) {
            try {
                std::regex re(find.text, find.caseSensitive ? std::regex::ECMAScript : (std::regex::ECMAScript | std::regex::icase));
                rep = std::regex_replace(ed.getText(a, b), re, find.replaceWith, std::regex_constants::format_first_only);
            } catch (...) {}
        }
        if (ans == cmYes) {
            std::string old = ed.getText(a, b);
            ed.erase(a, b);
            Pos e = ed.insert(a, rep);
            if (scoped && hi.line == b.line) hi.col += (int)rep.size() - (int)old.size();
            if (scoped) hi.line += (e.line - a.line) - (b.line - a.line);
            count++;
            if (o.backward) ed.setCursor(a);
            else ed.setCursor(e);
        } else {
            if (o.backward) ed.setCursor(a);
            else ed.setCursor(b);
        }
        ed.hasSel = false;
        if (!all) break;
    }
    if (count == 0 && !all) {
        Pos a, b;
        (void)a; (void)b;
    }
    if (all) messageBox("\x03" + std::to_string(count) + " occurrence" + (count == 1 ? "" : "s") + " replaced.", mbOK, "Information");
    else if (count == 0 && !find.promptReplace) messageBox("\x03Search string not found.", mbOK, "Information");
}

void App::gotoLine() {
    EditWindow* ew = activeEditor();
    if (!ew) return;
    std::string v;
    if (!inputBox("Go to Line Number", "~E~nter new line number", v, &set.gotoHistory)) return;
    int n = atoi(v.c_str());
    if (n < 1) return;
    ew->ed.moveTo(n - 1, 0, false);
    ew->ed.topLine = std::max(0, ew->ed.curLine - ew->ed.viewH / 2);
}

void App::locateFunction() {
    EditWindow* ew = activeEditor();
    if (!ew) return;
    std::string name;
    if (!inputBox("Locate Function", "~S~earch for function", name)) return;
    name = trim(name);
    if (name.empty()) return;
    Editor& ed = ew->ed;
    std::regex def("(^|[^A-Za-z0-9_])" + std::regex_replace(name, std::regex("[.^$|()\\[\\]{}*+?\\\\]"), "\\$&") + "\\s*\\(");
    int fallback = -1;
    for (int i = 0; i < ed.lineCount(); i++) {
        const std::string& l = ed.lines[i];
        if (!std::regex_search(l, def)) continue;
        std::string t = trim(l);
        if (fallback < 0) fallback = i;
        bool decl = !t.empty() && t.back() == ';';
        bool indented = !l.empty() && (l[0] == ' ' || l[0] == '\t');
        if (!decl && !indented) { ed.moveTo(i, 0, false); ed.topLine = std::max(0, i - 2); return; }
    }
    if (fallback >= 0) { ed.moveTo(fallback, 0, false); ed.topLine = std::max(0, fallback - 2); return; }
    messageBox("\x03" "Function " + name + " not found.", mbOK, "Locate Function");
}

// ---------------------------------------------------------------- options
void App::optCompiler() {
    const int W = 68, H = 23;
    Dialog d(W, H, "Compiler Options");
    Cluster* target = d.add(new Cluster(Rect(3, 3, 24, 2), {"D~O~S (16-bit)", "~W~indows (x64)"}, true));
    d.add(new Label(2, 2, "Tar~g~et", target));
    target->value = set.target;
    Cluster* model = d.add(new Cluster(Rect(30, 3, 15, 6), {"T~i~ny", "~S~mall", "Me~d~ium", "~C~ompact", "~L~arge", "~H~uge"}, true));
    d.add(new Label(29, 2, "~M~odel", model));
    model->value = set.model;
    Cluster* ints = d.add(new Cluster(Rect(48, 3, 17, 3), {"Default", "16-bit", "32-bit"}, true));
    d.add(new Label(47, 2, "I~n~t (Windows)", ints));
    ints->value = set.intSize;
    Cluster* opts = d.add(new Cluster(Rect(3, 7, 24, 4), {"Always C~+~+ (-P)", "Word ~a~lign (-a)", "Warnings", "Old ~f~or scope"}, false));
    d.add(new Label(2, 6, "O~p~tions", opts));
    opts->setChecked(0, set.forceCpp);
    opts->setChecked(1, set.wordAlign);
    opts->setChecked(2, set.warnings);
    opts->setChecked(3, set.oldForScope);
    std::vector<std::string> pers = {"Automatic (by file)"};
    for (auto& p : kPersonalities) pers.push_back(p.name);
    Cluster* per = d.add(new Cluster(Rect(3, 13, 62, 5), pers, true));
    d.add(new Label(2, 12, "Pe~r~sonality", per));
    per->value = set.personality;
    InputLine* defs = d.add(new InputLine(Rect(13, 19, 52, 1), set.defines));
    d.add(new Label(2, 19, "D~e~fines", defs));
    d.add(new Button(14, 21, 10, "O~K~", cmOK, true));
    d.add(new Button(28, 21, 10, "Cancel", cmCancel));
    d.add(new Button(42, 21, 10, "Help", cmHelp));
    d.onCommand = [&](Dialog&, int c) { if (c == cmHelp) { showHelp("Compiler options"); return true; } return false; };
    if (d.run() != cmOK) return;
    set.target = target->value;
    set.model = model->value;
    set.intSize = ints->value;
    set.forceCpp = opts->checked(0);
    set.wordAlign = opts->checked(1);
    set.warnings = opts->checked(2);
    set.oldForScope = opts->checked(3);
    set.personality = per->value;
    set.defines = trim(defs->value);
}

void App::optLinker() {
    Dialog d(50, 11, "Linker Options");
    Cluster* c = d.add(new Cluster(Rect(3, 3, 44, 2), {"Create ~m~ap file (-M)", "Windows ~G~UI subsystem (-W)"}, false));
    d.add(new Label(2, 2, "Output", c));
    c->setChecked(0, set.mapFile);
    c->setChecked(1, set.guiSubsystem);
    d.add(new StaticText(Rect(3, 5, 44, 1), "The GUI subsystem applies to Windows targets."));
    d.add(new Button(8, 8, 10, "O~K~", cmOK, true));
    d.add(new Button(20, 8, 10, "Cancel", cmCancel));
    d.add(new Button(32, 8, 10, "Help", cmHelp));
    d.onCommand = [&](Dialog&, int cmd) { if (cmd == cmHelp) { showHelp("Compiler options"); return true; } return false; };
    if (d.run() != cmOK) return;
    set.mapFile = c->checked(0);
    set.guiSubsystem = c->checked(1);
}

void App::optDirs() {
    Dialog d(64, 12, "Directories");
    InputLine* inc = d.add(new InputLine(Rect(3, 3, 58, 1), set.includeDirs));
    d.add(new Label(2, 2, "~I~nclude directories (separate with ;)", inc));
    InputLine* out = d.add(new InputLine(Rect(3, 6, 58, 1), set.outputDir));
    d.add(new Label(2, 5, "~O~utput directory (empty: beside the source)", out));
    d.add(new Button(14, 9, 10, "O~K~", cmOK, true));
    d.add(new Button(27, 9, 10, "Cancel", cmCancel));
    d.add(new Button(40, 9, 10, "Help", cmHelp));
    d.onCommand = [&](Dialog&, int c) { if (c == cmHelp) { showHelp("Compiler options"); return true; } return false; };
    d.setFocus(inc);
    if (d.run() != cmOK) return;
    set.includeDirs = trim(inc->value);
    set.outputDir = trim(out->value);
}

void App::optPrefs() {
    Dialog d(46, 11, "Preferences");
    Cluster* c = d.add(new Cluster(Rect(3, 3, 40, 3), {"~E~ditor files", "~D~esktop", "En~v~ironment (configuration)"}, false));
    d.add(new Label(2, 2, "~A~uto save", c));
    c->setChecked(0, set.autoSaveEditor);
    c->setChecked(1, set.autoSaveDesktop);
    c->setChecked(2, set.autoSaveConfig);
    d.add(new Button(6, 8, 10, "O~K~", cmOK, true));
    d.add(new Button(18, 8, 10, "Cancel", cmCancel));
    d.add(new Button(30, 8, 10, "Help", cmHelp));
    d.onCommand = [&](Dialog&, int cmd) { if (cmd == cmHelp) { showHelp("Environment"); return true; } return false; };
    if (d.run() != cmOK) return;
    set.autoSaveEditor = c->checked(0);
    set.autoSaveDesktop = c->checked(1);
    set.autoSaveConfig = c->checked(2);
}

void App::optEditor() {
    Dialog d(50, 15, "Editor Options");
    Cluster* c = d.add(new Cluster(Rect(3, 3, 44, 6), {"~I~nsert mode", "~A~utoindent mode", "~U~se tab character", "~P~ersistent blocks",
                                                        "~S~yntax highlight", "Create ~b~ackup files"}, false));
    d.add(new Label(2, 2, "~E~ditor options", c));
    c->setChecked(0, g_edOpts.insertMode);
    c->setChecked(1, g_edOpts.autoIndent);
    c->setChecked(2, g_edOpts.useTabChar);
    c->setChecked(3, g_edOpts.persistentBlocks);
    c->setChecked(4, g_edOpts.syntaxHighlight);
    c->setChecked(5, g_edOpts.backupFiles);
    InputLine* tab = d.add(new InputLine(Rect(13, 10, 6, 1), std::to_string(g_edOpts.tabSize), 2));
    d.add(new Label(2, 10, "~T~ab size", tab));
    d.add(new Button(8, 12, 10, "O~K~", cmOK, true));
    d.add(new Button(20, 12, 10, "Cancel", cmCancel));
    d.add(new Button(32, 12, 10, "Help", cmHelp));
    d.onCommand = [&](Dialog&, int cmd) { if (cmd == cmHelp) { showHelp("Editor commands"); return true; } return false; };
    if (d.run() != cmOK) return;
    g_edOpts.insertMode = c->checked(0);
    g_edOpts.autoIndent = c->checked(1);
    g_edOpts.useTabChar = c->checked(2);
    g_edOpts.persistentBlocks = c->checked(3);
    g_edOpts.syntaxHighlight = c->checked(4);
    g_edOpts.backupFiles = c->checked(5);
    int t = atoi(tab->value.c_str());
    if (t >= 1 && t <= 16) g_edOpts.tabSize = t;
    for (auto& w : wins) if (w->kind() == WK_EDIT) static_cast<EditWindow*>(w.get())->ed.stateValid = 0;
}

void App::optRun() {
    Dialog d(66, 15, "Run Options");
    InputLine* dos = d.add(new InputLine(Rect(3, 3, 60, 1), set.dosRunner));
    d.add(new Label(2, 2, "~D~OS programs are started with", dos));
    InputLine* win = d.add(new InputLine(Rect(3, 6, 60, 1), set.winRunner));
    d.add(new Label(2, 5, "~W~indows programs are started with (empty: directly)", win));
    d.add(new StaticText(Rect(3, 8, 60, 3), "%p program path   %a arguments   %d directory   %n file name\n"
                                            "Example: dosbox \"%p\"  or  dosbox-x -fastlaunch \"%p\"\n"
                                            "Alt+F5 shows the output of a program run in the console."));
    d.add(new Button(15, 12, 10, "O~K~", cmOK, true));
    d.add(new Button(28, 12, 10, "Cancel", cmCancel));
    d.add(new Button(41, 12, 10, "Help", cmHelp));
    d.onCommand = [&](Dialog&, int cmd) { if (cmd == cmHelp) { showHelp("Running programs"); return true; } return false; };
    d.setFocus(dos);
    if (d.run() != cmOK) return;
    set.dosRunner = trim(dos->value);
    set.winRunner = trim(win->value);
}

// ---------------------------------------------------------------- help
void App::showHelp(const std::string& topic) {
    if (extOf(topic) == ".h" && exists(joinPath(joinPath(home, "include"), topic))) {
        if (EditWindow* e = openFile(joinPath(joinPath(home, "include"), topic))) e->ed.readOnly = true;
        return;
    }
    HelpWindow* h = helpWindow(true);
    h->show(topic, !h->topic.empty());
    activate(h);
}

struct HeaderCache {
    bool loaded = false;
    std::vector<std::pair<std::string, std::vector<std::string>>> files;   // header name, lines
    std::set<std::string> functions;
};
static HeaderCache g_headers;

static void loadHeaders(const std::string& home) {
    if (g_headers.loaded) return;
    g_headers.loaded = true;
    std::string inc = joinPath(home, "include");
    std::error_code ec;
    std::vector<std::string> paths;
    for (auto& e : fs::recursive_directory_iterator(fs::u8path(inc), ec)) {
        if (e.path().extension() != ".h") continue;
        paths.push_back(e.path().u8string());
    }
    std::sort(paths.begin(), paths.end());
    std::regex fn("^[A-Za-z_][A-Za-z0-9_ \\*]*[ \\*\\(]([A-Za-z_][A-Za-z0-9_]*)\\)?\\s*\\(");
    for (auto& p : paths) {
        std::ifstream in(p);
        std::vector<std::string> lines;
        std::string l;
        while (std::getline(in, l)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
            std::smatch m;
            if (l.find(';') != std::string::npos && l.compare(0, 7, "typedef") != 0 && l.compare(0, 6, "struct") != 0 &&
                std::regex_search(l, m, fn)) {
                std::string n = m[1].str();
                if (n != "__attribute__" && n != "operator" && n.size() > 1 && n[0] != '_') g_headers.functions.insert(n);
            }
        }
        std::string rel = p.substr(std::min(p.size(), inc.size() + 1));
        for (auto& c : rel) if (c == '\\') c = '/';
        g_headers.files.push_back({rel, std::move(lines)});
    }
}

std::string App::lookupLibrary(const std::string& name) {
    if (name.empty()) return "";
    loadHeaders(home);
    std::regex word("(^|[^A-Za-z0-9_])" + name + "([^A-Za-z0-9_]|$)");
    std::string out;
    int found = 0;
    std::vector<std::string> where;
    for (auto& f : g_headers.files) {
        std::vector<std::string> hits;
        for (size_t i = 0; i < f.second.size(); i++) {
            const std::string& l = f.second[i];
            if (l.find(name) == std::string::npos || !std::regex_search(l, word)) continue;
            std::string t = trim(l);
            bool isProto = (t.find(name + "(") != std::string::npos || t.find(name + " (") != std::string::npos || t.find("(" + name + ")") != std::string::npos) &&
                           t.find(';') != std::string::npos && t.compare(0, 2, "/*") != 0;
            bool isDefine = t.compare(0, 7, "#define") == 0 && t.find(" " + name) != std::string::npos &&
                            std::regex_search(t, std::regex("^#define\\s+" + name + "\\b"));
            bool isType = (t.compare(0, 7, "typedef") == 0 || t.compare(0, 6, "struct") == 0 || t.compare(0, 5, "class") == 0 ||
                           t.compare(0, 6, "extern") == 0) && t.find(name) != std::string::npos;
            if (isProto || isDefine || isType) hits.push_back("  " + t);
            if (hits.size() >= 6) break;
        }
        if (!hits.empty()) {
            where.push_back(f.first);
            out += "\n Declared in {" + f.first + ":" + f.first + "}:\n\n";
            for (auto& h : hits) out += h + "\n";
            found++;
        }
        if (found >= 4) break;
    }
    if (!found) return "";
    std::string head = " " + name + "\n " + std::string(name.size(), (char)0xC4) + "\n";
    return head + out + "\n See also: {Index}  {Contents}";
}

void App::topicSearch() {
    std::string w;
    Window* a = active();
    if (EditWindow* ew = activeEditor()) {
        w = wordAt(ew->ed.lines[ew->ed.curLine], ew->ed.colOf(ew->ed.curLine, ew->ed.curVCol));
        if (w.empty()) { std::string s = ew->ed.selectedText(); if (s.find('\n') == std::string::npos) w = trim(s); }
    } else if (a && a->kind() == WK_HELP) {
        HelpWindow* h = static_cast<HelpWindow*>(a);
        if (h->sel >= 0 && h->sel < (int)h->links.size()) { h->show(h->links[h->sel].topic); return; }
    }
    if (w.empty()) { helpIndex(); return; }
    showHelp(w);
}

void App::helpIndex() {
    loadHeaders(home);
    std::vector<std::string> names;
    for (auto& kv : helpTopics()) names.push_back(kv.first);
    for (auto& f : g_headers.functions) names.push_back(f);
    for (auto& f : g_headers.files) names.push_back(f.first);
    std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) {
        std::string la = toLowerStr(a), lb = toLowerStr(b);
        return la != lb ? la < lb : a < b;
    });
    names.erase(std::unique(names.begin(), names.end()), names.end());
    Dialog d(50, 20, "Help Index");
    InputLine* in = d.add(new InputLine(Rect(3, 3, 32, 1), ""));
    d.add(new Label(2, 2, "~K~eyword", in));
    ListBox* lb = d.add(new ListBox(Rect(3, 5, 32, 13)));
    lb->items = names;
    d.add(new Button(37, 3, 11, "~S~how", cmOK, true));
    d.add(new Button(37, 6, 11, "Cancel", cmCancel));
    in->onChange = [&]() {
        std::string t = toLowerStr(in->value);
        for (int i = 0; i < (int)names.size(); i++)
            if (toLowerStr(names[i]).compare(0, t.size(), t) == 0) { lb->select(i); lb->top = std::max(0, i - 2); break; }
    };
    lb->onActivate = [&]() { d.press(cmOK); };
    d.setFocus(in);
    if (d.run() != cmOK || lb->sel < 0 || lb->sel >= (int)names.size()) return;
    std::string t = names[lb->sel];
    if (extOf(t) == ".h") {
        // show a header's contents as a topic
        for (auto& f : g_headers.files)
            if (f.first == t) {
                std::string p = joinPath(joinPath(home, "include"), t);
                openFile(p)->ed.readOnly = true;
                return;
            }
    }
    showHelp(t);
}

} // namespace ide
