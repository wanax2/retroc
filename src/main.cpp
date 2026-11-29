// main.cpp - rcc driver (TCC/BCC style command line)
#include "ast.h"
#include "obj.h"
#include "tasm.h"
#include "omf.h"
#include <algorithm>
#include <filesystem>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#include <limits.h>
#endif

ObjModule* generateModule(Program* prog);
ObjModule* generateModule64(Program* prog);
ObjModule* buildRuntimeModule64();
std::vector<uint8_t> linkPE(std::vector<ObjModule*>& mods, const std::string& entry, std::string* mapText);

static const char* kBanner = "RetroC 0.3  (Turbo C / Borland C++ dialect, 8086/8087 and x86-64)";

struct Personality { const char* name; int turboc; int borlandc; bool cpp; const char* desc; };
static const Personality kPersonalities[] = {
    {"tc1",   0x0100, 0,      false, "Turbo C 1.0"},
    {"tc15",  0x0105, 0,      false, "Turbo C 1.5"},
    {"tc2",   0x0201, 0,      false, "Turbo C 2.01"},
    {"tcpp1", 0x0296, 0,      true,  "Turbo C++ 1.0"},
    {"tcpp3", 0x0300, 0,      true,  "Turbo C++ 3.0"},
    {"bc2",   0x0297, 0x0200, true,  "Borland C++ 2.0"},
    {"bc3",   0x0410, 0x0410, true,  "Borland C++ 3.1"},
    {"bc4",   0x0452, 0x0452, true,  "Borland C++ 4.5"},
    {"bc5",   0x0520, 0x0520, true,  "Borland C++ 5.02"},
};

static std::string findHome(const char* argv0) {
    if (const char* e = getenv("RCC_HOME")) return e;
    std::string exe;
#ifdef _WIN32
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, buf, sizeof buf);
    exe = n > 0 ? std::string(buf, n) : std::string(argv0);
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    exe = n > 0 ? std::string(buf, n) : std::string(argv0);
#endif
    std::string d = dirName(exe);
    for (std::string cand : {d, d + "/..", d + "/../.."}) {
        if (fileExists(cand + "/include/stdio.h")) return cand;
    }
    return d + "/..";
}

static void usage() {
    printf("%s\n\n", kBanner);
    printf("Syntax is: rcc [ options ] file[s]\n");
    printf("  -e<name>   Executable file name (also -o <name>)\n");
    printf("  -I<path>   Include files directory\n");
    printf("  -D<name>[=<string>]  Define macro\n");
    printf("  -U<name>   Undefine macro\n");
    printf("  -a         Word-align structures (default byte)\n");
    printf("  -w-        Suppress warnings\n");
    printf("  -M         Write a link map (.MAP)\n");
    printf("  -l         Write an assembler listing (.LST) for .asm files\n");
    printf("  -v         Debug information for the IDE debugger (writes NAME.RDB)\n");
    printf("  -E         Preprocess only (to stdout)\n");
    printf("  -c         Compile only (check the source, do not link)\n");
    printf("  -V<ver>    Compiler personality: tc1 tc15 tc2 tcpp1 tcpp3 bc2 bc3 bc4 bc5\n");
    printf("  -twin64    Build a native Windows x64 console program (-W: Windows GUI subsystem)\n");
    printf("  -i16 -i32  Size of int for -twin64 (default 16 for Turbo C personalities, 32 for bc4/bc5)\n");
    printf("  -mt -ms -mm -mc -ml -mh  Memory model: tiny (.COM) small medium compact large huge\n");
    printf("  -P         Compile all files as C++ (default: .cpp/.cxx/.cc files only)\n");
    printf("  -f87       Use 8087 instructions (default)\n");
    printf("  -n<dir>    Output directory for .OBJ files written by -c\n");
    printf("\nFiles: .c .cpp C/C++ source, .asm assembler source (TASM/MASM syntax),\n");
    printf("       .obj OMF object files, .lib OMF libraries (DOS target)\n");
}

static std::vector<Token> preprocess(const std::string& file, const std::vector<std::string>& incs, const std::string& home,
                                     const std::vector<std::pair<std::string, std::string>>& defs,
                                     const std::vector<std::string>& undefs, const Personality& p) {
    Preprocessor pp;
    pp.userIncludeDirs = incs;
    pp.sysIncludeDirs.push_back(home + "/include");
    pp.define("__TURBOC__", strfmt("0x%04X", p.turboc));
    if (p.borlandc) pp.define("__BORLANDC__", strfmt("0x%04X", p.borlandc));
    pp.define("__SIZE_TYPE__", g_target.win64 ? "unsigned long long" : "unsigned");
    pp.define("__PTRDIFF_TYPE__", g_target.win64 ? "long long" : "int");
    if (g_target.win64) {
        pp.define("__WIN64__", "1"); pp.define("_WIN64", "1");
        pp.define("__WIN32__", "1"); pp.define("_WIN32", "1");
        pp.define("__FLAT__", "1"); pp.define("__X86_64__", "1");
        if (g_target.intSize == 4) pp.define("__INT32__", "1");
        if (g_target.gui) pp.define("__GUI__", "1");
        // the 16-bit compatible mode keeps __MSDOS__ so old "#ifdef __MSDOS__" code takes its DOS paths
        if (g_target.intSize == 2) pp.define("__MSDOS__", "1");
    } else {
    pp.define("__MSDOS__", "1");
    pp.define("__8086__", "1");
    {
        const char* mm = g_model.tiny ? "__TINY__" : g_model.huge ? "__HUGE__" : (g_model.farCode && g_model.farData) ? "__LARGE__"
                       : g_model.farCode ? "__MEDIUM__" : g_model.farData ? "__COMPACT__" : "__SMALL__";
        pp.define(mm, "1");
        if (g_model.farData) pp.define("__FARDATA__", "1");
        if (g_model.farCode) pp.define("__FARCODE__", "1");
    }
    }
    pp.define("__CDECL__", "1");
    if (g_lang.cxx) pp.define("__cplusplus", "1");
    pp.define("__RETROC__", "1");
    for (auto& d : defs) pp.define(d.first, d.second);
    for (auto& u : undefs) pp.undefine(u);
    return pp.run(file);
}

int main(int argc, char** argv) {
    std::vector<std::string> files, incs, undefs;
    std::vector<std::pair<std::string, std::string>> defs;
    std::string out;
    bool wantMap = false, ppOnly = false, compileOnly = false, quiet = false, packingSet = false, intSet = false, persSet = false;
    int forceCpp = 0;   // -P: 1 always C++, 0 by extension
    bool oldForScope = false;
    bool modelSet = false;
    bool wantList = false;
    std::string objDir;
    const Personality* pers = &kPersonalities[2];
    if (argc < 2) { usage(); return 1; }
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a.size() > 1 && (a[0] == '-' || (a[0] == '/' && a.size() < 8 && !fileExists(a)))) {
            std::string o = a.substr(1);
            if (o[0] == 'e') out = o.substr(1);
            else if (o == "o" && i + 1 < argc) out = argv[++i];
            else if (o[0] == 'I') { std::string d = o.substr(1); if (d.empty() && i + 1 < argc) d = argv[++i]; size_t s = 0; while (s <= d.size()) { size_t e = d.find(';', s); if (e == std::string::npos) e = d.size(); if (e > s) incs.push_back(d.substr(s, e - s)); s = e + 1; } }
            else if (o[0] == 'D') {
                std::string d = o.substr(1);
                size_t s = 0;
                while (s <= d.size()) {
                    size_t e = d.find(';', s); if (e == std::string::npos) e = d.size();
                    std::string one = d.substr(s, e - s);
                    if (!one.empty()) { size_t eq = one.find('='); if (eq == std::string::npos) defs.push_back({one, "1"}); else defs.push_back({one.substr(0, eq), one.substr(eq + 1)}); }
                    s = e + 1;
                }
            }
            else if (o[0] == 'U') undefs.push_back(o.substr(1));
            else if (o == "a") { g_target.packing = 2; packingSet = true; }
            else if (o == "a-") { g_target.packing = 1; packingSet = true; }
            else if (o.size() > 1 && o[0] == 'a' && isdigit((unsigned char)o[1])) { g_target.packing = atoi(o.c_str() + 1); packingSet = true; }
            else if (o == "twin64" || o == "W64" || o == "WC") g_target.win64 = true;
            else if (o == "tdos") g_target.win64 = false;
            else if (o == "W") { g_target.win64 = true; g_target.gui = true; }
            else if (o == "i16") { g_target.intSize = 2; intSet = true; }
            else if (o == "i32") { g_target.intSize = 4; intSet = true; }
            else if (o == "P") forceCpp = 1;
            else if (o == "Vd") oldForScope = true;
            else if (o == "P-") forceCpp = 0;
            else if (o == "w-") g_warnings = false;
            else if (o == "w") g_warnings = true;
            else if (o == "M") wantMap = true;
            else if (o == "l" || o == "la") wantList = true;
            else if (o == "v") g_debugInfo = true;
            else if (o == "v-") g_debugInfo = false;
            else if (o[0] == 'n' && o.size() > 1) objDir = o.substr(1);
            else if (o == "E") ppOnly = true;
            else if (o == "c") compileOnly = true;
            else if (o == "q") quiet = true;
            else if (o[0] == 'V') {
                std::string v = toLower(o.substr(1));
                bool ok = false;
                for (auto& p : kPersonalities) if (v == p.name) { pers = &p; ok = true; persSet = true; }
                if (!ok) { fprintf(stderr, "Unknown personality '%s'\n", v.c_str()); return 1; }
            }
            else if (o == "mt" || o == "ms" || o == "mm" || o == "mc" || o == "ml" || o == "mh") {
                g_model = MemModel();
                modelSet = true;
                switch (o[1]) {
                case 't': g_model.name = "tiny"; g_model.tiny = true; break;
                case 's': g_model.name = "small"; break;
                case 'm': g_model.name = "medium"; g_model.farCode = true; break;
                case 'c': g_model.name = "compact"; g_model.farData = true; break;
                case 'l': g_model.name = "large"; g_model.farCode = g_model.farData = true; break;
                case 'h': g_model.name = "huge"; g_model.farCode = g_model.farData = g_model.huge = true; break;
                }
            }
            else if (o == "f87" || o == "f" || o == "O" || o == "G" || o == "Z" || o == "N" || o == "r" || o == "r-" || o == "y" || o == "1" || o == "1-" || o == "K" || o == "K-" || o == "f-") {}
            else if (o == "h" || o == "?" || o == "help") { usage(); return 0; }
            else { fprintf(stderr, "Warning: unknown option %s ignored\n", a.c_str()); }
            continue;
        }
        files.push_back(a);
    }
    if (files.empty()) { usage(); return 1; }
    if (g_target.win64) {
        bool win32Compiler = !strcmp(pers->name, "bc4") || !strcmp(pers->name, "bc5");
        if (!intSet) g_target.intSize = win32Compiler ? 4 : 2;
        if (!packingSet) g_target.packing = win32Compiler ? 8 : 1;
        g_model = MemModel();
        g_model.name = "flat";
    } else if (g_target.intSize != 2) {
        fprintf(stderr, "-i32 is only available for the Windows target (-twin64)\n");
        return 1;
    }
    setupTarget();
    // C++ source files use a C++ personality: Borland C++ 3.1 unless one was chosen
    const Personality* cppPers = pers->cpp ? pers : &kPersonalities[6];
    auto isCppFile = [&](const std::string& f) {
        if (forceCpp) return true;
        std::string e = toLower(f.substr(f.rfind('.') == std::string::npos ? f.size() : f.rfind('.')));
        return e == ".cpp" || e == ".cxx" || e == ".cc" || e == ".c++";
    };
    auto setLang = [&](bool cxx) {
        g_lang = LangInfo();
        g_lang.cxx = cxx;
        if (!cxx) return;
        std::string n = cppPers->name;
        g_lang.templates = n != "tcpp1" && n != "bc2";
        g_lang.exceptions = n == "bc4" || n == "bc5";
        g_lang.bc5 = n == "bc5";
        g_lang.newForScope = g_lang.exceptions && !oldForScope;
    };
    (void)persSet;
    (void)modelSet;
    std::string home = findHome(argv[0]);
    if (!quiet) printf("%s\n", kBanner);

    try {
        if (ppOnly) {
            for (auto& f : files) {
                setLang(isCppFile(f));
                std::vector<Token> toks = preprocess(f, incs, home, defs, undefs, g_lang.cxx ? *cppPers : *pers);
                int line = -1;
                const std::string* file = nullptr;
                for (auto& t : toks) {
                    if (t.kind == TK_EOF) break;
                    if (t.loc.file != file || t.loc.line != line) {
                        if (t.loc.file != file) printf("\n#line %d \"%s\"\n", t.loc.line, t.loc.file->c_str());
                        else if (t.loc.line > line && t.loc.line - line < 8) for (int k = line; k < t.loc.line; k++) printf("\n");
                        else printf("\n#line %d\n", t.loc.line);
                        file = t.loc.file; line = t.loc.line;
                    } else if (t.space) printf(" ");
                    printf("%s", t.text.c_str());
                }
                printf("\n");
            }
            return 0;
        }
        auto extOf = [&](const std::string& f) {
            size_t dot = f.rfind('.');
            size_t slash = f.find_last_of("/\\");
            if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return std::string();
            return toLower(f.substr(dot));
        };
        auto isAsmFile = [&](const std::string& f) { return extOf(f) == ".asm"; };
        auto isObjFile = [&](const std::string& f) { return extOf(f) == ".obj" || extOf(f) == ".lib"; };
        // assembler sources first: a program written entirely in assembler takes its memory model
        // from .MODEL (or is a .COM file when it starts at ORG 100h)
        std::vector<ObjModule*> asmMods;
        std::string asmEntry;
        bool anyC = false;
        for (auto& f : files) if (!isAsmFile(f) && !isObjFile(f)) anyC = true;
        std::vector<ObjModule*> objMods, libMods;
        for (auto& f : files) {
            if (!isObjFile(f)) continue;
            if (g_target.win64) throw CompileError("Fatal: OMF object files (" + f + ") need the DOS target");
            for (ObjModule* m : readOmfFile(f)) {
                if (m->isLibrary) { libMods.push_back(m); continue; }
                if (!m->entry.empty()) {
                    if (!asmEntry.empty()) throw CompileError("Fatal: more than one module has an entry point (" + f + ")");
                    asmEntry = m->entry;
                }
                objMods.push_back(m);
            }
        }
        for (auto& f : files) {
            if (!isAsmFile(f)) continue;
            if (g_target.win64) throw CompileError("Fatal: assembler files (" + f + ") need the DOS target");
            if (!quiet) printf("%s:\n", f.c_str());
            AsmOptions ao;
            ao.includeDirs = incs;
            ao.includeDirs.push_back(home + "/include");
            ao.defines = defs;
            if (wantList) ao.listingFile = f.substr(0, f.rfind('.')) + ".lst";
            AsmResult r = assembleFile(f, ao);
            if (compileOnly) {
                std::string base = baseName(f);
                base = base.substr(0, base.rfind('.')) + ".obj";
                std::string op = objDir.empty() ? base : objDir + "/" + base;
                if (files.size() == 1 && !out.empty()) op = out;
                std::string err;
                if (!writeOmfFile(*r.mod, op, &err)) throw CompileError("Fatal: " + f + ": " + err);
                if (!quiet) printf("Wrote %s\n", op.c_str());
            }
            for (auto& l : r.includeLibs) {
                std::string ln = l;
                if (ln.size() >= 2 && (ln[0] == '"' || ln[0] == '<')) ln = ln.substr(1, ln.size() - 2);
                if (extOf(ln).empty()) ln += ".lib";
                std::string found;
                for (std::string cand : {dirName(f) + "/" + ln, ln, home + "/lib/" + ln})
                    if (fileExists(cand) || findFileCI(cand, found)) { if (found.empty()) found = cand; break; }
                if (found.empty()) throw CompileError("Fatal: INCLUDELIB " + ln + " not found");
                for (ObjModule* m : readOmfFile(found)) { m->isLibrary = true; libMods.push_back(m); }
            }
            if (r.hasEntry) {
                if (!asmEntry.empty()) throw CompileError("Fatal: more than one module has an entry point (END label)");
                asmEntry = r.mod->entry;
            }
            if (!anyC) {
                // a program written only in assembler: .MODEL decides (over -m)
                static const char* mn[] = {"tiny", "small", "medium", "compact", "large", "huge"};
                int md = r.model;
                if (md < 0 && r.entryOrg100) md = 0;
                bool comOut = !out.empty() && toLower(out).size() > 4 && toLower(out).substr(out.size() - 4) == ".com";
                if (md < 0 && comOut) md = 0;
                if (md >= 0) {
                    g_model = MemModel();
                    g_model.name = mn[md];
                    g_model.tiny = md == 0;
                    g_model.farCode = md == 2 || md == 4 || md == 5;
                    g_model.farData = md == 3 || md == 4 || md == 5;
                    g_model.huge = md == 5;
                    modelSet = true;
                    setupTarget();
                }
            }
            asmMods.push_back(r.mod);
        }
        std::vector<ObjModule*> mods;
        mods.push_back(g_target.win64 ? buildRuntimeModule64() : buildRuntimeModule());
        for (auto* m : asmMods) mods.push_back(m);
        for (auto* m : objMods) mods.push_back(m);
        for (auto* m : libMods) mods.push_back(m);    // user libraries come before the runtime library
        int idx = 0;
        auto compileOne = [&](const std::string& f, bool lib) {
            std::string modName = toUpper(baseName(f));
            size_t dot = modName.rfind('.');
            std::string stem = dot == std::string::npos ? modName : modName.substr(0, dot);
            if (!lib && !quiet) printf("%s:\n", f.c_str());
            bool cxx = lib ? (toLower(f).size() > 4 && toLower(f).substr(f.size() - 4) == ".cpp") : isCppFile(f);
            setLang(cxx);
            if (lib && cxx) { g_lang.templates = g_lang.exceptions = g_lang.bc5 = true; }   // the runtime uses every feature
            std::vector<Token> toks = preprocess(f, incs, home, defs, undefs, cxx ? *cppPers : *pers);
            Program* p = parseProgram(toks, strfmt("%s%d", stem.c_str(), idx++));
            ObjModule* m = g_target.win64 ? generateModule64(p) : generateModule(p);
            m->name = modName;
            m->isLibrary = lib;
            m->initFn = p->initFn;
            mods.push_back(m);
        };
        for (auto& f : files) if (!isAsmFile(f) && !isObjFile(f)) compileOne(f, false);
        if (compileOnly) {
            if (!quiet) printf("Compiled %d file%s, no errors\n", (int)files.size(), files.size() == 1 ? "" : "s");
            return 0;
        }
        // runtime library sources
        std::string libDir = home + "/lib";
        std::vector<std::string> libFiles;
        std::error_code ec;
        for (auto& e : std::filesystem::directory_iterator(libDir, ec)) {
            std::string n = e.path().filename().string();
            std::string ln = toLower(n);
            if ((ln.size() > 2 && ln.substr(ln.size() - 2) == ".c") || (ln.size() > 4 && ln.substr(ln.size() - 4) == ".cpp"))
                libFiles.push_back(libDir + "/" + n);
        }
        std::sort(libFiles.begin(), libFiles.end());
        // assembler modules of the runtime (DOS only)
        if (!g_target.win64)
            for (auto& e : std::filesystem::directory_iterator(libDir, ec)) {
                std::string n = e.path().filename().string();
                std::string ln = toLower(n);
                if (ln.size() > 4 && ln.substr(ln.size() - 4) == ".asm") {
                    bool sd = g_debugInfo;
                    g_debugInfo = false;
                    struct Restore { bool& r; bool v; ~Restore() { r = v; } } restore{g_debugInfo, sd};
                    AsmOptions ao;
                    AsmResult r = assembleFile(libDir + "/" + n, ao);
                    r.mod->isLibrary = true;
                    mods.push_back(r.mod);
                }
            }
        bool savedW = g_warnings, savedDbg = g_debugInfo;
        g_warnings = false;
        g_debugInfo = false;          // the runtime library has no debug information (stepping skips it)
        for (auto& f : libFiles) compileOne(f, true);
        g_warnings = savedW;
        g_debugInfo = savedDbg;

        if (out.empty()) {
            std::string b = files[0];
            size_t dot = b.rfind('.');
            size_t slash = b.find_last_of("/\\");
            if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) b = b.substr(0, dot);
            out = b + ".exe";
        } else if (out.find('.') == std::string::npos) out += g_model.tiny ? ".com" : ".exe";
        if (g_model.tiny && out.size() > 4 && toLower(out.substr(out.size() - 4)) == ".exe") out = out.substr(0, out.size() - 4) + ".com";
        std::string mapText;
        std::vector<uint8_t> exe = g_target.win64 ? linkPE(mods, "__start", wantMap ? &mapText : nullptr)
                                                  : linkExe(mods, asmEntry.empty() ? "__start" : asmEntry, wantMap ? &mapText : nullptr, 4096);
        FILE* fo = fopen(out.c_str(), "wb");
        if (!fo) fatal("Unable to create output file '%s'", out.c_str());
        fwrite(exe.data(), 1, exe.size(), fo);
        fclose(fo);
        if (g_debugInfo) {
            std::string rp = out.substr(0, out.rfind('.')) + ".rdb";
            std::string err;
            if (!writeDebugInfo(rp, mods, g_target.win64, &err)) throw CompileError("Fatal: " + err);
        }
        if (wantMap) {
            std::string mp = out.substr(0, out.rfind('.')) + ".map";
            FILE* fm = fopen(mp.c_str(), "w");
            if (fm) { fputs(mapText.c_str(), fm); fclose(fm); }
        }
        if (!quiet) printf("Linked %s (%u bytes)\n", out.c_str(), (unsigned)exe.size());
    } catch (CompileError& e) {
        fflush(stdout);
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}
