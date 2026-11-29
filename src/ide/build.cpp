// build.cpp - compiling, running, messages, projects, configuration
#include "ide.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace ide {

// ---------------------------------------------------------------- compiler command line
std::string App::exeFor(const std::string& src) const {
    std::string f = fileName(src);
    size_t dot = f.rfind('.');
    std::string stem = dot == std::string::npos ? f : f.substr(0, dot);
    std::string dir = set.outputDir.empty() ? dirOf(src) : absPath(set.outputDir);
    std::string ext = (set.target == 0 && set.model == 0) ? ".com" : ".exe";
    return joinPath(dir, stem + ext);
}

std::string App::compilerArgs() const {
    std::string a;
    if (set.target == 1) {
        a += set.guiSubsystem ? " -W" : " -twin64";
        if (set.intSize == 1) a += " -i16";
        else if (set.intSize == 2) a += " -i32";
    } else {
        static const char* m[] = {"-mt", "-ms", "-mm", "-mc", "-ml", "-mh"};
        a += std::string(" ") + m[std::max(0, std::min(5, set.model))];
    }
    if (set.personality > 0 && set.personality <= 9) a += std::string(" -V") + kPersonalities[set.personality - 1].opt;
    if (set.forceCpp) a += " -P";
    if (set.wordAlign) a += " -a";
    if (!set.warnings) a += " -w-";
    if (set.oldForScope) a += " -Vd";
    if (set.mapFile) a += " -M";
    if (set.sourceDebug) a += " -v";
    std::stringstream ds(set.defines);
    std::string d;
    while (std::getline(ds, d, ';')) {
        d = trim(d);
        if (!d.empty()) a += " " + quoteArg("-D" + d);
    }
    std::stringstream is(set.includeDirs);
    while (std::getline(is, d, ';')) {
        d = trim(d);
        if (!d.empty()) a += " " + quoteArg("-I" + absPath(d));
    }
    return a;
}

std::vector<std::string> App::buildFiles(std::string* exe, std::string* mainName) {
    std::vector<std::string> files;
    if (prj.open()) {
        for (size_t i = 0; i < prj.files.size(); i++) {
            std::string p = projectFilePath((int)i);
            std::string e = extOf(p);
            if (e == ".h" || e == ".hpp" || e == ".prj") continue;
            files.push_back(p);
        }
        std::string f = fileName(prj.path);
        size_t dot = f.rfind('.');
        std::string stem = dot == std::string::npos ? f : f.substr(0, dot);
        std::string dir = set.outputDir.empty() ? projectDir() : absPath(set.outputDir);
        *exe = joinPath(dir, stem + ((set.target == 0 && set.model == 0) ? ".com" : ".exe"));
        *mainName = fileName(prj.path);
        return files;
    }
    EditWindow* w = topEditor();
    if (!w) return files;
    if (w->path.empty()) {
        if (!saveEditor(w, true)) return files;
    }
    files.push_back(w->path);
    *exe = exeFor(w->path);
    *mainName = fileName(w->path);
    return files;
}

// an assembler program decides its own memory model: HELLO.COM may be built instead of HELLO.EXE
static std::string actualExe(const std::string& exe) {
    if (fileTime(exe) >= 0) return exe;
    std::string other = exe;
    if (other.size() > 4) {
        std::string e = other.substr(other.size() - 4);
        for (auto& c : e) c = (char)tolower((unsigned char)c);
        if (e == ".exe") other = other.substr(0, other.size() - 4) + ".com";
        else if (e == ".com") other = other.substr(0, other.size() - 4) + ".exe";
    }
    return fileTime(other) >= 0 ? other : exe;
}

// compiler options each program was last built with during this session
static std::map<std::string, std::string> g_buildStamp;

bool App::upToDate(const std::vector<std::string>& files, const std::string& exe) {
    std::string stamp = compilerArgs();
    for (auto& f : files) stamp += "|" + f;
    auto it = g_buildStamp.find(exe);
    if (it == g_buildStamp.end() || it->second != stamp) return false;
    long long t = fileTime(exe);
    if (t < 0) return false;
    if (fileTime(rccPath) > t) return false;
    for (auto& f : files) {
        if (fileTime(f) > t) return false;
        // headers in the same directory
        std::error_code ec;
        (void)ec;
    }
    // any modified header in an open editor
    for (auto& w : wins)
        if (w->kind() == WK_EDIT && static_cast<EditWindow*>(w.get())->ed.modified) return false;
    // header files next to the sources that are newer than the program
    for (auto& f : files) {
        std::ifstream in(f);
        std::string line;
        std::regex inc("^\\s*#\\s*include\\s*\"([^\"]+)\"");
        std::smatch m;
        while (std::getline(in, line)) {
            if (std::regex_search(line, m, inc)) {
                std::string h = joinPath(dirOf(f), m[1].str());
                if (fileTime(h) > t) return false;
            }
        }
    }
    return true;
}

static int countLines(const std::string& f) {
    FILE* fp = fopen(f.c_str(), "rb");
    if (!fp) return 0;
    int n = 0, c, last = '\n';
    while ((c = fgetc(fp)) != EOF) { if (c == '\n') n++; last = c; }
    if (last != '\n') n++;
    fclose(fp);
    return n;
}

static void waitKey() {
    for (;;) {
        Event e = getEvent();
        if (e.type == Event::KEY) return;
        if (e.type == Event::MOUSE && e.down) return;
    }
}

bool App::build(bool compileOnly, bool force) {
    std::string exe, mainName;
    std::vector<std::string> files = buildFiles(&exe, &mainName);
    if (files.empty()) {
        if (prj.open()) messageBox("The project has no source files.", mbOK, "Make");
        return false;
    }
    // save the editors (the compiler reads the files from disk)
    for (auto& w : wins) {
        if (w->kind() != WK_EDIT) continue;
        EditWindow* e = static_cast<EditWindow*>(w.get());
        if (e->path.empty() || e->isClipboard) continue;
        if (!e->ed.modified && exists(e->path)) continue;
        if (set.autoSaveEditor || messageBox("\x03" + e->displayName() + " has been modified.\n\x03Save it before compiling?", mbYesNo, "Confirm") == cmYes)
            if (!saveEditor(e, false)) return false;
    }
    if (!compileOnly && !force && upToDate(files, actualExe(exe))) {
        lastExe = actualExe(exe);
        return true;
    }
    if (compileOnly && files.size() > 1) {
        // compile only the file in the active editor
        EditWindow* w = topEditor();
        if (w && !w->path.empty()) files = {w->path};
    }
    std::string dir = prj.open() ? projectDir() : dirOf(files[0]);
    std::string objDir = set.outputDir.empty() ? dirOf(files[0]) : absPath(set.outputDir);
    std::string cmd = quoteArg(rccPath) + compilerArgs() + (compileOnly ? " -c " + quoteArg("-n" + objDir) : " -e" + quoteArg(exe));
    for (auto& f : files) cmd += " " + quoteArg(f);

    int total = 0;
    for (auto& f : files) total += countLines(f);
    std::string target = set.target == 1 ? "Windows x64" : std::string("DOS ") + kModelNames[set.model];
    Dialog box(46, 13, compileOnly ? "Compiling" : "Making");
    std::string compiling = compileOnly ? fileName(files[0]) : (files.size() == 1 ? fileName(files[0]) : std::to_string(files.size()) + " files");
    auto body = [&](const std::string& state, int warn, int err) {
        char buf[512];
        snprintf(buf, sizeof buf,
                 " Main file: %s\n Compiling: %s\n\n                    Total\n Lines compiled:    %d\n       Warnings:    %d\n         Errors:    %d\n\n Target: %s\n\x03%s",
                 mainName.c_str(), compiling.c_str(), total, warn, err, target.c_str(), state.c_str());
        return std::string(buf);
    };
    StaticText* st = box.add(new StaticText(Rect(2, 1, 42, 11), body("", 0, 0)));
    st->text = body("", 0, 0);
    showInfoBox(&box);
    std::string out;
    int rc = runCapture(cmd, dir, &out);
    closeInfoBox();
    MessageWindow* mw = messageWindow(true);
    mw->msgs.clear();
    mw->sel = mw->top = 0;
    if (rc < 0) {
        mw->msgs.push_back({"Unable to run the compiler: " + rccPath, "", 0, 2});
        lastErrors = 1; lastWarnings = 0;
    } else {
        parseMessages(out, dir, mw);
        if (rc != 0 && lastErrors == 0) lastErrors = 1;
    }
    lastBuildLines = total;
    bool ok = rc == 0 && lastErrors == 0;
    if (ok && !compileOnly) {
        lastExe = actualExe(exe);
        std::string stamp = compilerArgs();
        for (auto& f : files) stamp += "|" + f;
        g_buildStamp[actualExe(exe)] = stamp;
    }
    // result box: wait for a key, like the original
    st->text = body(ok ? (lastWarnings ? "Warnings: Press any key" : "Success: Press any key") : "Errors: Press any key", lastWarnings, lastErrors);
    if (!(ok && !lastWarnings && buildNoWait)) {     // Run and the debugger go on after a clean build
        pushLayer([&](Screen& s) { box.draw(s); s.hideCursor(); });
        waitKey();
        popLayer();
    }
    if (lastErrors || lastWarnings) {
        activate(mw);
        for (int i = 0; i < (int)mw->msgs.size(); i++)
            if (!mw->msgs[i].file.empty()) { mw->select(i, true); break; }
    }
    return ok;
}

void App::parseMessages(const std::string& out, const std::string& dir, MessageWindow* mw) {
    lastErrors = lastWarnings = 0;
    std::regex diag("^(Error|Warning) (.+) ([0-9]+): (.*)$");
    std::stringstream ss(out);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.compare(0, 7, "RetroC ") == 0) continue;
        std::smatch m;
        if (std::regex_match(line, m, diag)) {
            Message msg;
            msg.kind = m[1] == "Error" ? 2 : 1;
            std::string f = m[2].str();
            bool abs = !f.empty() && (f[0] == '/' || f[0] == '\\' || (f.size() > 1 && f[1] == ':'));
            msg.file = absPath(abs ? f : joinPath(dir, f));
            msg.line = atoi(m[3].str().c_str());
            msg.text = m[1].str() + " " + fileName(f) + " " + m[3].str() + ": " + m[4].str();
            if (msg.kind == 2) lastErrors++; else lastWarnings++;
            mw->msgs.push_back(msg);
            continue;
        }
        if (line.compare(0, 6, "Fatal:") == 0 || line.compare(0, 5, "Error") == 0) {
            mw->msgs.push_back({line, "", 0, 2});
            lastErrors++;
            continue;
        }
        if (line.compare(0, 7, "Linked ") == 0) {
            std::string rest = line.substr(7);
            size_t sp = rest.rfind(" (");
            std::string name = sp == std::string::npos ? rest : rest.substr(0, sp);
            mw->msgs.push_back({"Linking " + fileName(name) + ":", "", 0, 3});
            if (sp != std::string::npos) mw->msgs.push_back({"  Program size " + rest.substr(sp + 2, rest.size() - sp - 3), "", 0, 0});
            continue;
        }
        if (line.size() > 1 && line.back() == ':' && line.find(' ') == std::string::npos) {
            mw->msgs.push_back({"Compiling " + fileName(line.substr(0, line.size() - 1)) + ":", "", 0, 3});
            continue;
        }
        if (line.compare(0, 8, "Warning:") == 0) { mw->msgs.push_back({line, "", 0, 1}); lastWarnings++; continue; }
        mw->msgs.push_back({line, "", 0, 0});
    }
}

void App::gotoMessage(const Message& m, bool focusEditor) {
    if (m.file.empty()) return;
    Window* prevActive = active();
    EditWindow* e = findEditor(m.file);
    if (!e) {
        if (!exists(m.file)) return;
        e = openFile(m.file);
        if (!e) return;
    }
    int line = std::max(0, std::min(m.line - 1, e->ed.lineCount() - 1));
    e->ed.curLine = line;
    e->ed.curVCol = 0;
    e->ed.hasSel = false;
    // centre the line
    int h = std::max(1, e->ed.viewH);
    // keep the line out from under the Message window
    if (MessageWindow* mw = messageWindow(false)) {
        Rect in = e->inner();
        if (mw->r.y > in.y && mw->r.y < in.bottom() && mw->r.x < in.right() && mw->r.right() > in.x) h = std::max(1, mw->r.y - in.y);
    }
    if (line < e->ed.topLine || line >= e->ed.topLine + h) e->ed.topLine = std::max(0, line - h / 2);
    e->ed.leftCol = 0;
    if (focusEditor) {
        e->ed.highlightLine = -1;
        activate(e);
    } else {
        for (auto& w : wins) if (w->kind() == WK_EDIT) static_cast<EditWindow*>(w.get())->ed.highlightLine = -1;
        e->ed.highlightLine = line;
        // keep the message window on top, but put the editor right behind it
        activate(e);
        if (prevActive) activate(prevActive);
    }
}

void App::nextMessage(int dir) {
    MessageWindow* mw = messageWindow(false);
    if (!mw || mw->msgs.empty()) return;
    int n = (int)mw->msgs.size();
    for (int k = 1; k <= n; k++) {
        int i = mw->sel + dir * k;
        if (i < 0 || i >= n) break;
        if (!mw->msgs[i].file.empty()) {
            mw->select(i, false);
            gotoMessage(mw->msgs[i], true);
            return;
        }
    }
}

#ifdef _WIN32
// "dosbox" is rarely on the PATH on Windows: look in the usual install folders
static std::string findDosBox(const std::string& name) {
    char buf[MAX_PATH];
    if (SearchPathA(nullptr, (name + ".exe").c_str(), nullptr, MAX_PATH, buf, nullptr)) return buf;
    std::vector<std::string> roots;
    for (const char* v : {"ProgramFiles(x86)", "ProgramFiles", "ProgramW6432", "LOCALAPPDATA"})
        if (const char* r = getenv(v)) roots.push_back(r);
    roots.push_back("C:\\");
    for (auto& r : roots) {
        std::error_code ec;
        for (auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(r), ec)) {
            std::string dn = toLowerStr(e.path().filename().u8string());
            if (dn.compare(0, 6, "dosbox") != 0) continue;
            for (const char* exe : {"DOSBox.exe", "dosbox-x.exe", "dosbox.exe", "dosbox-staging.exe"}) {
                std::string p = joinPath(e.path().u8string(), exe);
                if (exists(p)) return p;
            }
        }
    }
    return "";
}
#endif

void App::runProgram() {
    buildNoWait = true;
    bool built = build(false, false);
    buildNoWait = false;
    if (!built) return;
    std::string exe = lastExe;
    if (exe.empty() || !exists(exe)) { messageBox("The program has not been built.", mbOK, "Run"); return; }
    std::string tmpl = set.target == 1 ? set.winRunner : set.dosRunner;
    std::string cmd;
    if (set.target == 0 && trim(tmpl).empty()) {
        messageBox("\x03No DOS launcher is configured.\n\n\x03Set one in Options|Run (for example\n\x03dosbox \"%p\").", mbOK, "Run");
        return;
    }
    if (trim(tmpl).empty()) cmd = quoteArg(exe) + (set.runArgs.empty() ? "" : " " + set.runArgs);
    else {
        cmd = tmpl;
        bool hasP = cmd.find("%p") != std::string::npos;
        auto rep = [&](const std::string& k, const std::string& v) {
            size_t p = 0;
            while ((p = cmd.find(k, p)) != std::string::npos) { cmd.replace(p, k.size(), v); p += v.size(); }
        };
        rep("%p", exe);
        rep("%d", dirOf(exe));
        rep("%n", fileName(exe));
        rep("%a", set.runArgs);
        if (!hasP) cmd += " " + quoteArg(exe) + (set.runArgs.empty() ? "" : " " + set.runArgs);
    }
#ifdef _WIN32
    // resolve a bare "dosbox" / "dosbox-x" launcher
    if (set.target == 0) {
        std::string first = cmd.substr(0, cmd.find(' '));
        std::string lf = toLowerStr(first);
        if (lf == "dosbox" || lf == "dosbox-x" || lf == "dosbox.exe" || lf == "dosbox-x.exe") {
            std::string full = findDosBox(lf.substr(0, lf.find('.')));
            if (full.empty()) {
                messageBox("\x03" "DOSBox was not found.\n\n\x03Install DOSBox, or set the full path of the\n\x03" "DOS launcher in Options|Run.", mbOK, "Run");
                return;
            }
            cmd = quoteArg(full) + cmd.substr(first.size());
        }
    }
#endif
    std::string err;
    g_term->runProgram(cmd, dirOf(exe), &err);
    if (!err.empty()) messageBox(err + "\n\nCheck the launcher in Options|Run.", mbOK, "Run");
}

void App::compileInfo() {
    std::string t;
    t += " Current directory: " + currentDir() + "\n";
    EditWindow* w = topEditor();
    t += " Current file:      " + (w ? w->displayName() : std::string("(none)")) + "\n";
    t += " Project:           " + (prj.open() ? fileName(prj.path) : std::string("(none)")) + "\n\n";
    t += " Target:            " + std::string(set.target == 1 ? "Windows x64 console" : "DOS 16-bit") + "\n";
    if (set.target == 0) t += " Memory model:      " + std::string(kModelNames[set.model]) + "\n";
    t += " Personality:       " + std::string(set.personality ? kPersonalities[set.personality - 1].name : "Automatic") + "\n\n";
    t += " Lines compiled:    " + std::to_string(lastBuildLines) + "\n";
    t += " Warnings:          " + std::to_string(lastWarnings) + "\n";
    t += " Errors:            " + std::to_string(lastErrors) + "\n";
    t += " Program:           " + (lastExe.empty() ? std::string("(not built)") : fileName(lastExe) + "  " + std::to_string(fileSize(lastExe)) + " bytes") + "\n";
    t += " Compiler:          " + rccPath;
    Dialog d(66, 20, "Information");
    d.add(new StaticText(Rect(2, 2, 62, 14), t));
    d.add(new Button(28, 17, 10, "O~K~", cmOK, true));
    d.run();
}

// ---------------------------------------------------------------- project
std::string App::projectDir() const { return dirOf(prj.path); }

std::string App::projectFilePath(int i) const {
    const std::string& f = prj.files[i];
    bool abs = !f.empty() && (f[0] == '/' || f[0] == '\\' || (f.size() > 1 && f[1] == ':'));
    return abs ? f : absPath(joinPath(projectDir(), f));
}

void App::openProject(const std::string& path) {
    if (prj.open()) closeProject();
    prj = Project();
    prj.path = absPath(path);
    std::ifstream in(prj.path);
    if (in) {
        std::string line;
        bool opts = false;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == ';') continue;
            if (line[0] == '[') { opts = toLowerStr(line) == "[options]"; continue; }
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = trim(line.substr(0, eq)), v = line.substr(eq + 1);
            if (!opts && k == "file") prj.files.push_back(v);
            else if (opts) applyKeyValue(k, v);
        }
    }
    projectWindow(true);
    addRecent(prj.path);
}

void App::saveProject() {
    if (!prj.open()) return;
    std::ofstream o(prj.path, std::ios::trunc);
    if (!o) { messageBox("Unable to write " + prj.path, mbOK, "Error"); return; }
    o << "[RetroC Project]\n";
    for (auto& f : prj.files) o << "file=" << f << "\n";
    o << "[Options]\n" << settingsText(false);
}

void App::closeProject() {
    if (!prj.open()) return;
    saveProject();
    if (ProjectWindow* p = projectWindow(false)) closeWindow(p);
    prj = Project();
}

void App::addProjectItem() {
    if (!prj.open()) return;
    std::string p = fileDialog("Add to Project List", "*.c*;*.asm;*.obj;*.lib", false);
    if (p.empty()) return;
    std::string rel = p;
    std::string d = projectDir();
    if (p.size() > d.size() + 1 && p.compare(0, d.size(), d) == 0 && (p[d.size()] == '/' || p[d.size()] == '\\')) rel = p.substr(d.size() + 1);
    for (auto& f : prj.files) if (f == rel) return;
    prj.files.push_back(rel);
    saveProject();
    ProjectWindow* pw = projectWindow(true);
    pw->sel = (int)prj.files.size() - 1;
}

void App::deleteProjectItem(int idx) {
    if (idx < 0 || idx >= (int)prj.files.size()) return;
    prj.files.erase(prj.files.begin() + idx);
    saveProject();
}

// ---------------------------------------------------------------- configuration
static std::string joinList(const std::vector<std::string>& v) {
    std::string o;
    for (size_t i = 0; i < v.size(); i++) o += (i ? "\x1F" : "") + v[i];
    return o;
}
static std::vector<std::string> splitList(const std::string& s) {
    std::vector<std::string> v;
    size_t st = 0;
    while (st < s.size()) {
        size_t e = s.find('\x1F', st);
        if (e == std::string::npos) e = s.size();
        if (e > st) v.push_back(s.substr(st, e - st));
        st = e + 1;
    }
    return v;
}

std::string App::settingsText(bool env) const {
    std::ostringstream o;
    o << "target=" << (set.target == 1 ? "win64" : "dos") << "\n";
    o << "model=" << set.model << "\n";
    o << "int=" << set.intSize << "\n";
    o << "personality=" << (set.personality ? kPersonalities[set.personality - 1].opt : "auto") << "\n";
    o << "cpp=" << set.forceCpp << "\nalign=" << set.wordAlign << "\nwarnings=" << set.warnings << "\noldfor=" << set.oldForScope << "\n";
    o << "map=" << set.mapFile << "\ngui=" << set.guiSubsystem << "\ndebug=" << set.sourceDebug << "\n";
    o << "defines=" << set.defines << "\ninclude=" << set.includeDirs << "\noutput=" << set.outputDir << "\n";
    o << "args=" << set.runArgs << "\n";
    if (env) {
        o << "dosrunner=" << set.dosRunner << "\nwinrunner=" << set.winRunner << "\n";
        o << "tabsize=" << g_edOpts.tabSize << "\nautoindent=" << g_edOpts.autoIndent << "\nusetab=" << g_edOpts.useTabChar << "\n";
        o << "persistent=" << g_edOpts.persistentBlocks << "\nsyntax=" << g_edOpts.syntaxHighlight << "\nbackup=" << g_edOpts.backupFiles << "\n";
        o << "insert=" << g_edOpts.insertMode << "\n";
        o << "autosave.editor=" << set.autoSaveEditor << "\nautosave.desktop=" << set.autoSaveDesktop << "\nautosave.config=" << set.autoSaveConfig << "\n";
        o << "recent=" << joinList(set.recent) << "\nfind=" << joinList(set.findHistory) << "\nreplace=" << joinList(set.replaceHistory) << "\n";
    }
    return o.str();
}

void App::applyKeyValue(const std::string& k, const std::string& v) {
    auto b = [&]() { return v == "1" || v == "true" || v == "yes"; };
    if (k == "target") set.target = v == "win64" ? 1 : 0;
    else if (k == "model") set.model = std::max(0, std::min(5, atoi(v.c_str())));
    else if (k == "int") set.intSize = std::max(0, std::min(2, atoi(v.c_str())));
    else if (k == "personality") {
        set.personality = 0;
        for (int i = 0; i < 9; i++) if (v == kPersonalities[i].opt) set.personality = i + 1;
    }
    else if (k == "cpp") set.forceCpp = b();
    else if (k == "align") set.wordAlign = b();
    else if (k == "warnings") set.warnings = b();
    else if (k == "oldfor") set.oldForScope = b();
    else if (k == "map") set.mapFile = b();
    else if (k == "debug") set.sourceDebug = b();
    else if (k == "gui") set.guiSubsystem = b();
    else if (k == "defines") set.defines = v;
    else if (k == "include") set.includeDirs = v;
    else if (k == "output") set.outputDir = v;
    else if (k == "args") set.runArgs = v;
    else if (k == "dosrunner") set.dosRunner = v;
    else if (k == "winrunner") set.winRunner = v;
    else if (k == "tabsize") g_edOpts.tabSize = std::max(1, std::min(16, atoi(v.c_str())));
    else if (k == "autoindent") g_edOpts.autoIndent = b();
    else if (k == "usetab") g_edOpts.useTabChar = b();
    else if (k == "persistent") g_edOpts.persistentBlocks = b();
    else if (k == "syntax") g_edOpts.syntaxHighlight = b();
    else if (k == "backup") g_edOpts.backupFiles = b();
    else if (k == "insert") g_edOpts.insertMode = b();
    else if (k == "autosave.editor") set.autoSaveEditor = b();
    else if (k == "autosave.desktop") set.autoSaveDesktop = b();
    else if (k == "autosave.config") set.autoSaveConfig = b();
    else if (k == "recent") set.recent = splitList(v);
    else if (k == "find") set.findHistory = splitList(v);
    else if (k == "replace") set.replaceHistory = splitList(v);
}

static std::string userConfigDir() {
#ifdef _WIN32
    if (const char* a = getenv("APPDATA")) return joinPath(a, "RetroC");
#else
    if (const char* x = getenv("XDG_CONFIG_HOME")) return joinPath(x, "retroc");
    if (const char* h = getenv("HOME")) return joinPath(joinPath(h, ".config"), "retroc");
#endif
    return ".";
}

void App::loadConfig() {
    if (scripted) {
        configPath = "rcide.cfg";
        if (!exists(configPath)) return;
    } else if (exists("rcide.cfg")) configPath = absPath("rcide.cfg");
    else configPath = joinPath(userConfigDir(), "rcide.cfg");
    std::ifstream in(configPath);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos || line[0] == ';' || line[0] == '[') continue;
        applyKeyValue(trim(line.substr(0, eq)), line.substr(eq + 1));
    }
}

void App::saveConfig() {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(dirOf(configPath)), ec);
    std::ofstream o(configPath, std::ios::trunc);
    if (!o) return;
    o << "[RetroC IDE]\n" << settingsText(true);
}

void App::saveDesktop() {
    std::ofstream o("rcide.dsk", std::ios::trunc);
    if (!o) return;
    o << "[RetroC Desktop]\n";
    if (prj.open()) o << "project=" << prj.path << "\n";
    for (auto& w : wins) {
        if (w->kind() != WK_EDIT) continue;
        EditWindow* e = static_cast<EditWindow*>(w.get());
        if (e->path.empty() || e->isClipboard) continue;
        Rect r = e->zoomed ? e->saved : e->r;
        o << "file=" << e->ed.curLine << "," << e->ed.curVCol << "," << e->ed.topLine << "," << r.x << "," << r.y << "," << r.w << "," << r.h << ","
          << e->zoomed << "," << e->path << "\n";
    }
}

bool App::loadDesktop() {
    std::ifstream in("rcide.dsk");
    if (!in) return false;
    std::string line;
    bool any = false;
    Rect d = desktop();
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, 8, "project=") == 0) { if (exists(line.substr(8))) { openProject(line.substr(8)); any = true; } continue; }
        if (line.compare(0, 5, "file=") != 0) continue;
        int cl, cv, tl, x, y, w, h, z;
        int consumed = 0;
        if (sscanf(line.c_str() + 5, "%d,%d,%d,%d,%d,%d,%d,%d,%n", &cl, &cv, &tl, &x, &y, &w, &h, &z, &consumed) < 8 || consumed == 0) continue;
        std::string path = line.substr(5 + consumed);
        if (!exists(path)) continue;
        EditWindow* e = openFile(path);
        if (!e) continue;
        e->ed.curLine = std::max(0, std::min(cl, e->ed.lineCount() - 1));
        e->ed.curVCol = std::max(0, cv);
        e->ed.topLine = std::max(0, std::min(tl, e->ed.lineCount() - 1));
        Rect r(x, y, w, h);
        if (r.w >= 16 && r.h >= 4 && r.right() <= d.right() && r.bottom() <= d.bottom() && r.y >= d.y) e->r = r;
        if (z) { e->zoomed = false; zoom(e); }
        any = true;
    }
    return any;
}

} // namespace ide
